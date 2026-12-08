/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
 *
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

#ifndef PCL_ONEAPI_FILTERS_IMPL_PASSTHROUGH_HPP_
#define PCL_ONEAPI_FILTERS_IMPL_PASSTHROUGH_HPP_
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/passthrough.h>

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::PassThrough<PointT>::filterAsync(PointCloudDev& output,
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
    // Ensure async copy reading input_ completes before replacing output storage.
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

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
pcl::oneapi::PassThrough<PointT>::applyFilter(PointCloudDev& output)
{
  applyFilterAsync(output, {}).wait_and_throw();
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT>
sycl::event
pcl::oneapi::PassThrough<PointT>::applyFilterAsync(PointCloudDev& output,
                                                   const std::vector<sycl::event>& deps)
{
  if (!filter_field_name_.empty() &&
      !(filter_field_idx_ == FIELD_IDX_X || filter_field_idx_ == FIELD_IDX_Y ||
        filter_field_idx_ == FIELD_IDX_Z)) {
    PCL_WARN("[pcl::%s::applyFilter] Unable to find field name in point type.\n",
             getClassName().c_str());
    // indices.clear ();
    removed_indices_->release();
    return sycl::event{};
  }

  sycl::queue& q = this->getQueue();
  const int point_size = static_cast<int>(input_->size());
  if (point_size == 0) {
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

  const float const_filter_limit_min_ = filter_limit_min_;
  const float const_filter_limit_max_ = filter_limit_max_;
  bool is_empty = filter_field_name_.empty();
  const uint8_t const_filter_field_idx_ = filter_field_idx_;
  const bool const_negative = negative_;

  if (!sum_buf_.empty() && sum_buf_.getQueue().get_context() != q.get_context()) {
    sum_buf_.release();
  }
  if (sum_buf_.empty()) {
    sum_buf_.create(1, DEVICE_MEMORY, &q);
  }
  if (!tmp_points_.empty() && tmp_points_.getQueue().get_context() != q.get_context()) {
    tmp_points_.release();
  }
  if (tmp_points_.size() < static_cast<std::size_t>(point_size)) {
    tmp_points_.create(static_cast<std::size_t>(point_size), DEVICE_MEMORY, &q);
  }

  constexpr int CTA_SIZE_CPU = 512;
  constexpr int CTA_SIZE_GPU = 64;

  int block = q.get_device().is_gpu() ? CTA_SIZE_GPU : CTA_SIZE_CPU;
  int grid = (point_size + block - 1) / block;

  sycl::event zero_ev = q.fill(sum_buf_.ptr(), 0, 1);

  sycl::event compact_ev = q.submit([&](sycl::handler& h) {
    h.depends_on(zero_ev);
    if (!deps.empty()) {
      h.depends_on(deps);
    }
    auto in = input_->points.ptr();
    auto out = tmp_points_.ptr();
    auto sum_ptr = sum_buf_.ptr();

    // int [0] is to sum
    // int [1] is the output index to write buffer
    sycl::local_accessor<int> local_tmp(sycl::range<1>(2), h);

    h.parallel_for(
        sycl::nd_range(sycl::range<1>(grid) * sycl::range<1>(block),
                       sycl::range<1>(block)),
        [=](sycl::nd_item<1> item_ct1) {
          local_tmp[0] = 0;
          int idx = item_ct1.get_global_linear_id();

          bool finite_check = false;
          bool field_check = false;
          bool combine_check = false;

          if (idx < point_size) {
            finite_check = (sycl::isfinite(in[idx].x) && sycl::isfinite(in[idx].y) &&
                            sycl::isfinite(in[idx].z));
            if (is_empty) {
              finite_check = 0;
            }

            field_check =
                (in[idx].data[const_filter_field_idx_] >= const_filter_limit_min_) &&
                (in[idx].data[const_filter_field_idx_] <= const_filter_limit_max_);

            if (const_negative)
              field_check = !field_check;

            combine_check = finite_check && field_check;
          }

          auto v =
              sycl::atomic_ref<int,
                               sycl::memory_order::relaxed,
                               sycl::memory_scope::device,
                               sycl::access::address_space::global_space>(sum_ptr[0]);

          auto local_v =
              sycl::atomic_ref<int,
                               sycl::memory_order::relaxed,
                               sycl::memory_scope::work_group,
                               sycl::access::address_space::local_space>(local_tmp[0]);
          sycl::group_barrier(item_ct1.get_group());

          int local_idx = 0;
          if (idx < point_size) {
            if (combine_check) {
              local_idx = local_v.fetch_add(1);
            }
          }

          sycl::group_barrier(item_ct1.get_group());

          if (idx < point_size) {
            if (item_ct1.get_local_linear_id() == 0) {
              local_tmp[1] = v.fetch_add(local_tmp[0]);
            }
          }

          sycl::group_barrier(item_ct1.get_group());
          if (idx < point_size) {
            if (combine_check) {
              int out_idx = local_tmp[1] + local_idx;
              out[out_idx] = in[idx];
            }
          }
        });
  });

  int count = 0;
  q.memcpy(&count, sum_buf_.ptr(), sizeof(int), compact_ev).wait_and_throw();

  if (count == 0) {
    output.clear();
    if (extract_removed_indices_) {
      indices_->copyTo(*removed_indices_);
    }
    return sycl::event{};
  }

  const bool input_is_device =
      (sycl::get_pointer_type(input_->points.ptr(), q.get_context()) ==
       sycl::usm::alloc::device);
  if (input_is_device) {
    output.points.create(static_cast<std::size_t>(count), DEVICE_MEMORY, &q);
  }
  else {
    output.points.create(static_cast<std::size_t>(count), &q);
  }
  sycl::event copy_ev =
      q.memcpy(output.points.ptr(), tmp_points_.ptr(), sizeof(PointT) * count);
  output.height = 1;      // downsampling breaks the organized structure
  output.is_dense = true; // we filter out invalid points
  output.width = output.size();

  if (extract_removed_indices_) {
    int removed_idx_no = static_cast<int>(indices_->size()) - count;
    if (removed_idx_no == 0) {
      removed_indices_->release();
      return copy_ev;
    }

    int indices_size = static_cast<int>(indices_->size());
    block = q.get_device().is_gpu() ? CTA_SIZE_GPU : CTA_SIZE_CPU;
    grid = (indices_size + block - 1) / block;

    pcl::oneapi::DeviceArray<int> tmp_indices;
    tmp_indices.create(indices_->size(), DEVICE_MEMORY, &q);

    sycl::event zero_rem_ev = q.fill(sum_buf_.ptr(), 0, 1);

    sycl::event rem_ev = q.submit([&](sycl::handler& h) {
      h.depends_on(zero_rem_ev);
      auto in = input_->points.ptr();
      auto input_indices = indices_->ptr();
      auto out = tmp_indices.ptr();
      auto sum_ptr = sum_buf_.ptr();

      // int [0] is to sum
      // int [1] is the output index to write buffer
      sycl::local_accessor<int> local_tmp(sycl::range<1>(2), h);

      h.parallel_for(
          sycl::nd_range(sycl::range<1>(grid) * sycl::range<1>(block),
                         sycl::range<1>(block)),
          [=](sycl::nd_item<1> item_ct1) {
            local_tmp[0] = 0;
            int idx = item_ct1.get_global_linear_id();

            bool finite_check = false;
            bool field_check = false;
            bool combine_check = false;

            if (idx < indices_size) {
              PointT xyz_point = in[input_indices[idx]];
              finite_check =
                  (sycl::isfinite(xyz_point.x) && sycl::isfinite(xyz_point.y) &&
                   sycl::isfinite(xyz_point.z));
              if (is_empty) {
                finite_check = !finite_check;
              }

              field_check =
                  (xyz_point.data[const_filter_field_idx_] < const_filter_limit_min_) &&
                  (xyz_point.data[const_filter_field_idx_] >= const_filter_limit_max_);

              if (const_negative)
                field_check = !field_check;

              combine_check = !finite_check || field_check;
            }

            auto v =
                sycl::atomic_ref<int,
                                 sycl::memory_order::relaxed,
                                 sycl::memory_scope::device,
                                 sycl::access::address_space::global_space>(sum_ptr[0]);

            auto local_v = sycl::atomic_ref<int,
                                            sycl::memory_order::relaxed,
                                            sycl::memory_scope::work_group,
                                            sycl::access::address_space::local_space>(
                local_tmp[0]);
            sycl::group_barrier(item_ct1.get_group());

            int local_idx = 0;
            if (idx < point_size) {
              if (combine_check) {
                local_idx = local_v.fetch_add(1);
              }
            }

            sycl::group_barrier(item_ct1.get_group());

            if (idx < indices_size) {
              if (item_ct1.get_local_linear_id() == 0) {
                local_tmp[1] = v.fetch_add(local_tmp[0]);
              }
            }

            sycl::group_barrier(item_ct1.get_group());
            if (idx < indices_size) {
              if (combine_check) {
                int out_idx = local_tmp[1] + local_idx;
                out[out_idx] = input_indices[idx];
              }
            }
          });
    });

    removed_indices_->create(static_cast<std::size_t>(removed_idx_no), &q);
    q.memcpy((*removed_indices_).ptr(),
             tmp_indices.ptr(),
             static_cast<std::size_t>(removed_idx_no) * sizeof(int),
             rem_ev)
        .wait_and_throw();
  }

  return copy_ev;
}
#define PCL_INSTANTIATE_OneAPI_PassThrough(T)                                          \
  template class PCL_EXPORTS pcl::oneapi::PassThrough<T>;

#endif // PCL_ONEAPI_FILTERS_IMPL_PASSTHROUGH_HPP_
