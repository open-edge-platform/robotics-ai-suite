/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2009, Willow Garage, Inc.
 *  All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of the copyright holder(s) nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 * $Id$
 *
 */
#ifndef PCL_ONEAPI_FILTERS_IMPL_VOXEL_GRID_H_
#define PCL_ONEAPI_FILTERS_IMPL_VOXEL_GRID_H_

#include <pcl/common/common.h>
#include <pcl/common/io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/voxel_grid.h>

#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <oneapi/dpl/numeric>
#include <tbb/parallel_sort.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <limits>

#define DEBUG 0
#define PERF 0

#if PERF
#include <chrono>
using time_point = decltype(std::chrono::steady_clock::now());
static inline time_point
get_time_point()
{
  return std::chrono::steady_clock::now();
}
static inline double
get_duration(const time_point& from, const time_point& to)
{
  return std::chrono::duration_cast<std::chrono::duration<double>>(to - from).count();
}
#endif

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::VoxelGrid<PointT>::filterAsync(PointCloudDev& output,
                                            const std::vector<sycl::event>& deps)
{
  if (!initCompute()) {
    return deps.size() == 1 ? deps.front() : sycl::event{};
  }

  validateInputQueueContext();

  sycl::event ev;
  if (input_.get() == &output) {
    PointCloudDev output_temp;
    ev = applyFilterAsync(output_temp, deps);
    // Ensure async centroid kernel reading input_ completes before replacing output.
    ev.wait_and_throw();
    output_temp.header = input_->header;
    output_temp.sensor_origin_ = input_->sensor_origin_;
    output_temp.sensor_orientation_ = input_->sensor_orientation_;
    output = output_temp;
  }
  else {
    output.header = input_->header;
    output.sensor_origin_ = input_->sensor_origin_;
    output.sensor_orientation_ = input_->sensor_orientation_;
    ev = applyFilterAsync(output, deps);
  }

  deinitCompute();
  return ev;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::VoxelGrid<PointT>::filterAsync(const float* d_points,
                                            std::size_t num_points,
                                            PointCloudDev& output,
                                            std::size_t point_stride_bytes,
                                            const std::vector<sycl::event>& deps)
{
  if (num_points == 0) {
    output.clear();
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return this->getQueue().submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }
  if (!d_points) {
    throw std::invalid_argument(
        "pcl::oneapi::VoxelGrid::filterAsync: d_points must not be null");
  }

  const std::size_t stride_bytes =
      (point_stride_bytes == 0) ? (3 * sizeof(float)) : point_stride_bytes;
  if (stride_bytes < 3 * sizeof(float) || (stride_bytes % sizeof(float)) != 0) {
    throw std::invalid_argument(
        "pcl::oneapi::VoxelGrid::filterAsync: point_stride_bytes must be 0 or a "
        "multiple of sizeof(float) >= 3 * sizeof(float)");
  }

  return filterStridedAsync(
      d_points, num_points, stride_bytes / sizeof(float), output, deps);
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
pcl::oneapi::VoxelGrid<PointT>::filter(const float* d_points,
                                       std::size_t num_points,
                                       PointCloudDev& output,
                                       std::size_t point_stride_bytes)
{
  filterAsync(d_points, num_points, output, point_stride_bytes, {}).wait_and_throw();
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
pcl::oneapi::VoxelGrid<PointT>::applyFilter(PointCloudDev& output)
{
  applyFilterAsync(output, {}).wait_and_throw();
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::VoxelGrid<PointT>::applyFilterAsync(PointCloudDev& output,
                                                 const std::vector<sycl::event>& deps)
{
  static_assert(sizeof(PointT) >= 3 * sizeof(float) &&
                    (sizeof(PointT) % sizeof(float)) == 0,
                "pcl::oneapi::VoxelGrid requires PointT with leading float x, y, z");
  const float* in_ptr =
      input_->empty() ? nullptr : reinterpret_cast<const float*>(input_->points.ptr());
  return filterStridedAsync(
      in_ptr, input_->size(), sizeof(PointT) / sizeof(float), output, deps);
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::VoxelGrid<PointT>::filterStridedAsync(const float* in_ptr,
                                                   std::size_t num_points,
                                                   std::size_t stride_floats,
                                                   PointCloudDev& output,
                                                   const std::vector<sycl::event>& deps)
{
  sycl::queue& q = this->getQueue();
  if (num_points == 0 || !in_ptr) {
    output.clear();
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return q.submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }

  const bool has_field = !(filter_field_name_.empty());
  const uint8_t const_filter_field_idx = filter_field_idx_;
  const float const_filter_limit_min = static_cast<float>(filter_limit_min_);
  const float const_filter_limit_max = static_cast<float>(filter_limit_max_);
  const bool const_filter_limit_negative = filter_limit_negative_;

  auto ensure_buf = [&](auto& buf, std::size_t needed, MemoryType mem_type) {
    if (!buf.empty() && buf.getQueue().get_context() != q.get_context()) {
      buf.release();
    }
    if (buf.size() < needed) {
      buf.create(needed, mem_type, &q);
    }
  };

  const bool is_cpu_dev = q.get_device().is_cpu();
  constexpr std::size_t kMinMaxWg = 256;
  constexpr std::size_t kMaxMinMaxGroups = 64;
  const std::size_t num_mm_groups =
      std::min<std::size_t>(kMaxMinMaxGroups, (num_points + kMinMaxWg - 1) / kMinMaxWg);

  ensure_buf(minmax_buf_, num_mm_groups * 2, DEVICE_MEMORY);
  ensure_buf(index_vector_, num_points, is_cpu_dev ? SHARED_MEMORY : DEVICE_MEMORY);
  ensure_buf(is_head_, num_points, DEVICE_MEMORY);
  ensure_buf(voxel_id_, num_points, DEVICE_MEMORY);
  ensure_buf(voxel_ranges_, num_points, DEVICE_MEMORY);

  // Step 1: Single-kernel work-group min/max bounding box reduction (no runtime scratch
  // allocs).
  sycl::float4* mm_ptr = minmax_buf_.ptr();
  sycl::event minmax_ev = q.submit([&](sycl::handler& cgh) {
    if (!deps.empty()) {
      cgh.depends_on(deps);
    }
    sycl::local_accessor<sycl::float4, 1> lmin(kMinMaxWg, cgh);
    sycl::local_accessor<sycl::float4, 1> lmax(kMinMaxWg, cgh);
    cgh.parallel_for(
        sycl::nd_range<1>(num_mm_groups * kMinMaxWg, kMinMaxWg),
        [=](sycl::nd_item<1> item) {
          const std::size_t lid = item.get_local_id(0);
          const std::size_t gid = item.get_group(0);
          const std::size_t stride = num_mm_groups * kMinMaxWg;

          sycl::float4 mn(FLT_MAX, FLT_MAX, FLT_MAX, 0.0f);
          sycl::float4 mx(-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f);

          for (std::size_t i = gid * kMinMaxWg + lid; i < num_points; i += stride) {
            const float* p = in_ptr + i * stride_floats;
            const float px = p[0];
            const float py = p[1];
            const float pz = p[2];
            if (!(sycl::isfinite(px) && sycl::isfinite(py) && sycl::isfinite(pz))) {
              continue;
            }
            if (has_field) {
              const float fval = p[const_filter_field_idx];
              if (const_filter_limit_negative) {
                if ((fval > const_filter_limit_min) &&
                    (fval < const_filter_limit_max)) {
                  continue;
                }
              }
              else {
                if ((fval < const_filter_limit_min) ||
                    (fval > const_filter_limit_max)) {
                  continue;
                }
              }
            }
            const sycl::float4 v(px, py, pz, 0.0f);
            mn = sycl::fmin(mn, v);
            mx = sycl::fmax(mx, v);
          }

          lmin[lid] = mn;
          lmax[lid] = mx;
          sycl::group_barrier(item.get_group());

          for (std::size_t off = kMinMaxWg / 2; off > 0; off >>= 1) {
            if (lid < off) {
              lmin[lid] = sycl::fmin(lmin[lid], lmin[lid + off]);
              lmax[lid] = sycl::fmax(lmax[lid], lmax[lid + off]);
            }
            sycl::group_barrier(item.get_group());
          }

          if (lid == 0) {
            mm_ptr[gid] = lmin[0];
            mm_ptr[num_mm_groups + gid] = lmax[0];
          }
        });
  });

  sycl::float4 h_part[kMaxMinMaxGroups * 2];
  q.memcpy(h_part, mm_ptr, num_mm_groups * 2 * sizeof(sycl::float4), minmax_ev)
      .wait_and_throw();

  sycl::float4 min_p(FLT_MAX, FLT_MAX, FLT_MAX, 0.0f);
  sycl::float4 max_p(-FLT_MAX, -FLT_MAX, -FLT_MAX, 0.0f);
  for (std::size_t g = 0; g < num_mm_groups; ++g) {
    min_p = sycl::fmin(min_p, h_part[g]);
    max_p = sycl::fmax(max_p, h_part[num_mm_groups + g]);
  }

  if (!std::isfinite(min_p.x()) || !std::isfinite(max_p.x()) || min_p.x() > max_p.x()) {
    output.clear();
    return sycl::event{};
  }

  // Step 2: Calculate grid dimensions and check for integer overflow.
  const std::int64_t dx =
      static_cast<std::int64_t>((max_p.x() - min_p.x()) * inverse_leaf_size_[0]) + 1;
  const std::int64_t dy =
      static_cast<std::int64_t>((max_p.y() - min_p.y()) * inverse_leaf_size_[1]) + 1;
  const std::int64_t dz =
      static_cast<std::int64_t>((max_p.z() - min_p.z()) * inverse_leaf_size_[2]) + 1;

  if ((dx * dy * dz) >
      static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max())) {
    PCL_WARN("[pcl::%s::applyFilter] Leaf size is too small for the input dataset. "
             "Integer indices would overflow.\n",
             getClassName().c_str());
    const bool input_is_device =
        (sycl::get_pointer_type(in_ptr, q.get_context()) == sycl::usm::alloc::device);
    if (input_is_device) {
      output.points.create(num_points, DEVICE_MEMORY, &q);
    }
    else {
      output.points.create(num_points, &q);
    }
    output.width = static_cast<unsigned int>(num_points);
    output.height = 1;
    output.is_dense = false;
    PointT* out_ptr = output.points.ptr();
    return q.parallel_for(sycl::range<1>(num_points), [=](sycl::id<1> idx) {
      const float* p = in_ptr + idx[0] * stride_floats;
      PointT pt{};
      pt.x = p[0];
      pt.y = p[1];
      pt.z = p[2];
      out_ptr[idx[0]] = pt;
    });
  }

  min_b_[0] = static_cast<int>(std::floor(min_p.x() * inverse_leaf_size_[0]));
  max_b_[0] = static_cast<int>(std::floor(max_p.x() * inverse_leaf_size_[0]));
  min_b_[1] = static_cast<int>(std::floor(min_p.y() * inverse_leaf_size_[1]));
  max_b_[1] = static_cast<int>(std::floor(max_p.y() * inverse_leaf_size_[1]));
  min_b_[2] = static_cast<int>(std::floor(min_p.z() * inverse_leaf_size_[2]));
  max_b_[2] = static_cast<int>(std::floor(max_p.z() * inverse_leaf_size_[2]));

  div_b_ = max_b_ - min_b_ + 1;
  div_b_[3] = 0;
  divb_mul_ = sycl::int4({1, div_b_[0], div_b_[0] * div_b_[1], 0});

  // Step 3: Compute <voxel_key, point_index> pairs on device.
  sycl::int2* idx_vec_ptr = index_vector_.ptr();
  const sycl::float4 const_inverse_leaf_size = inverse_leaf_size_;
  const sycl::int4 const_min_b = min_b_;
  const sycl::int4 const_divb_mul = divb_mul_;

  sycl::event keys_ev = q.submit([&](sycl::handler& cgh) {
    cgh.parallel_for(sycl::range<1>(num_points), [=](sycl::id<1> idx) {
      const int current_index = static_cast<int>(idx[0]);
      const float* p = in_ptr + idx[0] * stride_floats;
      const float px = p[0];
      const float py = p[1];
      const float pz = p[2];

      if (!(sycl::isfinite(px) && sycl::isfinite(py) && sycl::isfinite(pz))) {
        idx_vec_ptr[current_index] = sycl::int2(INT_MAX, current_index);
        return;
      }

      if (has_field) {
        const float fval = p[const_filter_field_idx];
        if (const_filter_limit_negative) {
          if ((fval >= const_filter_limit_min) && (fval <= const_filter_limit_max)) {
            idx_vec_ptr[current_index] = sycl::int2(INT_MAX, current_index);
            return;
          }
        }
        else {
          if ((fval < const_filter_limit_min) || (fval > const_filter_limit_max)) {
            idx_vec_ptr[current_index] = sycl::int2(INT_MAX, current_index);
            return;
          }
        }
      }

      const int ijk0 = static_cast<int>(sycl::floor(px * const_inverse_leaf_size[0])) -
                       const_min_b[0];
      const int ijk1 = static_cast<int>(sycl::floor(py * const_inverse_leaf_size[1])) -
                       const_min_b[1];
      const int ijk2 = static_cast<int>(sycl::floor(pz * const_inverse_leaf_size[2])) -
                       const_min_b[2];

      const int voxel_index = ijk0 * const_divb_mul[0] + ijk1 * const_divb_mul[1] +
                              ijk2 * const_divb_mul[2];
      idx_vec_ptr[current_index] = sycl::int2(voxel_index, current_index);
    });
  });

  if (is_cpu_dev || !q.is_in_order()) {
    keys_ev.wait_and_throw();
  }

  // Step 4: Sort <voxel_key, point_index> pairs.
  auto policy = ::oneapi::dpl::execution::make_device_policy(q);
  if (is_cpu_dev) {
    tbb::parallel_sort(
        idx_vec_ptr,
        idx_vec_ptr + num_points,
        [](const sycl::int2& x1, const sycl::int2& x2) { return x1.x() < x2.x(); });
  }
  else {
    std::sort(
        policy,
        idx_vec_ptr,
        idx_vec_ptr + num_points,
        [](const sycl::int2& x1, const sycl::int2& x2) { return x1.x() < x2.x(); });
  }

  // Step 5: GPU-resident run-length boundary extraction.
  int* is_head_ptr = is_head_.ptr();
  int* voxel_id_ptr = voxel_id_.ptr();
  sycl::event head_ev = q.submit([&](sycl::handler& cgh) {
    cgh.parallel_for(sycl::range<1>(num_points), [=](sycl::id<1> idx) {
      const std::size_t i = idx[0];
      const int k = idx_vec_ptr[i].x();
      is_head_ptr[i] =
          (k != INT_MAX && (i == 0 || k != idx_vec_ptr[i - 1].x())) ? 1 : 0;
    });
  });

  if (!q.is_in_order()) {
    head_ev.wait_and_throw();
  }

  ::oneapi::dpl::inclusive_scan(
      policy, is_head_ptr, is_head_ptr + num_points, voxel_id_ptr);

  int num_voxels = 0;
  q.memcpy(&num_voxels, voxel_id_ptr + (num_points - 1), sizeof(int)).wait_and_throw();

  if (num_voxels <= 0) {
    output.clear();
    return sycl::event{};
  }

  sycl::int2* ranges_ptr = voxel_ranges_.ptr();
  sycl::event ranges_ev = q.submit([&](sycl::handler& cgh) {
    cgh.parallel_for(sycl::range<1>(num_points), [=](sycl::id<1> idx) {
      const std::size_t i = idx[0];
      const int k = idx_vec_ptr[i].x();
      if (k == INT_MAX) {
        return;
      }
      const int pos = voxel_id_ptr[i] - 1;
      if (i == 0 || idx_vec_ptr[i - 1].x() != k) {
        ranges_ptr[pos].x() = static_cast<int>(i);
      }
      if (i + 1 == num_points || idx_vec_ptr[i + 1].x() != k) {
        ranges_ptr[pos].y() = static_cast<int>(i + 1);
      }
    });
  });

  int total = num_voxels;
  const sycl::int2* active_ranges_ptr = ranges_ptr;
  sycl::event centroid_dep_ev = ranges_ev;

  if (min_points_per_voxel_ > 1) {
    ensure_buf(filtered_ranges_, static_cast<std::size_t>(num_voxels), DEVICE_MEMORY);
    ensure_buf(count_buf_, 1, DEVICE_MEMORY);
    sycl::int2* filt_ptr = filtered_ranges_.ptr();
    int* cnt_ptr = count_buf_.ptr();
    const unsigned int min_pts = min_points_per_voxel_;

    sycl::event zero_ev = q.fill(cnt_ptr, 0, 1);
    sycl::event compact_ev = q.submit([&](sycl::handler& cgh) {
      cgh.depends_on({ranges_ev, zero_ev});
      cgh.parallel_for(sycl::range<1>(static_cast<std::size_t>(num_voxels)),
                       [=](sycl::id<1> idx) {
                         const sycl::int2 r = ranges_ptr[idx[0]];
                         if (static_cast<unsigned int>(r.y() - r.x()) >= min_pts) {
                           sycl::atomic_ref<int,
                                            sycl::memory_order::relaxed,
                                            sycl::memory_scope::device,
                                            sycl::access::address_space::global_space>
                               counter(cnt_ptr[0]);
                           const int out_pos = counter.fetch_add(1);
                           filt_ptr[out_pos] = r;
                         }
                       });
    });

    q.memcpy(&total, cnt_ptr, sizeof(int), compact_ev).wait_and_throw();
    if (total <= 0) {
      output.clear();
      return sycl::event{};
    }
    active_ranges_ptr = filt_ptr;
    centroid_dep_ev = sycl::event{};
  }

  // Step 6: Compute voxel centroids on GPU and return event without waiting.
  const bool input_is_device =
      (sycl::get_pointer_type(in_ptr, q.get_context()) == sycl::usm::alloc::device);
  if (input_is_device) {
    output.points.create(static_cast<std::size_t>(total), DEVICE_MEMORY, &q);
  }
  else {
    output.points.create(static_cast<std::size_t>(total), &q);
  }
  output.height = 1;      // downsampling breaks the organized structure
  output.is_dense = true; // we filter out invalid points
  output.width = output.size();

  PointT* out_ptr = output.points.ptr();
  return q.submit([&](sycl::handler& cgh) {
    cgh.depends_on(centroid_dep_ev);
    cgh.parallel_for(
        sycl::range<1>(static_cast<std::size_t>(total)), [=](sycl::id<1> idx) {
          const sycl::int2 r = active_ranges_ptr[idx[0]];
          sycl::float4 sum(0.0f, 0.0f, 0.0f, 0.0f);
          const int count = r.y() - r.x();
          for (int j = r.x(); j < r.y(); ++j) {
            const float* pt =
                in_ptr + static_cast<std::size_t>(idx_vec_ptr[j].y()) * stride_floats;
            sum += sycl::float4(pt[0], pt[1], pt[2], 0.0f);
          }
          sum /= static_cast<float>(count);

          PointT p{};
          p.x = sum.x();
          p.y = sum.y();
          p.z = sum.z();
          out_ptr[idx[0]] = p;
        });
  });
}

#define PCL_INSTANTIATE_OneAPI_VoxelGrid(T)                                            \
  template class PCL_EXPORTS pcl::oneapi::VoxelGrid<T>;

#endif // PCL_ONEAPI_FILTERS_IMPL_VOXEL_GRID_H_
