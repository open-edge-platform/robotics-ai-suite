/**********************************************************************
 * Copyright (c) 2021 Intel Corporation. All Rights Reserved
 *
 * THE BSD LICENSE
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *************************************************************************/

#ifndef FLANN_KDTREE_DPCPP_BUILDER_H_
#define FLANN_KDTREE_DPCPP_BUILDER_H_
#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif
#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <sycl/sycl.hpp>

#include "device_array.h"
#include "flann/defines.h"
#include "kdtree_dpcpp_3d_index_internal.h"

#include <cstdint>
#include <limits>
#include <ostream>

namespace flann
{
namespace device
{
namespace kd_tree_builder_detail
{
//! normal node: contains the split dimension and value
//! leaf node: left == index of first point, right == index of last point + 1
struct SplitInfo
{
    union
    {
        struct
        {
            int left;
            int right;
        };
        struct
        {
            int split_dim;
            float split_val;
        };
    };
};

inline uint64_t expand_bits_21(uint32_t v)
{
    uint64_t x = v & 0x1fffffu;
    x = (x | (x << 32)) & 0x001f00000000ffffULL;
    x = (x | (x << 16)) & 0x001f0000ff0000ffULL;
    x = (x | (x << 8)) & 0x100f00f00f00f00fULL;
    x = (x | (x << 4)) & 0x10c30c30c30c30c3ULL;
    x = (x | (x << 2)) & 0x1249249249249249ULL;
    return x;
}

inline uint64_t morton3d_63(uint32_t x, uint32_t y, uint32_t z)
{
    return (expand_bits_21(x) << 2) | (expand_bits_21(y) << 1) | expand_bits_21(z);
}

inline uint32_t quantize_21_isotropic(float coord, float bmin, float half_max_ext)
{
    if (!(half_max_ext > 0.0f))
        return 0u;
    const float norm = sycl::clamp((0.5f * coord - 0.5f * bmin) / half_max_ext, 0.0f, 1.0f);
    return static_cast<uint32_t>(norm * 2097151.0f);
}

inline int common_prefix_len(const uint64_t *morton, int n, int i, int j)
{
    if (j < 0 || j >= n)
        return -1;
    const uint64_t mi = morton[i];
    const uint64_t mj = morton[j];
    if (mi != mj)
        return static_cast<int>(sycl::clz(mi ^ mj));
    return 64 + static_cast<int>(sycl::clz(static_cast<uint32_t>(i) ^ static_cast<uint32_t>(j)));
}

inline float component(const sycl::float4 &v, int dim)
{
    if (dim == 0)
        return v.x();
    if (dim == 1)
        return v.y();
    return v.z();
}

} // namespace kd_tree_builder_detail
} // namespace device

inline std::ostream &operator<<(std::ostream &stream,
                                const device::kd_tree_builder_detail::SplitInfo &s)
{
    stream << "(split l/r: " << s.left << " " << s.right << "  split:" << s.split_dim << " "
           << s.split_val << ")";
    return stream;
}

class DeviceKdTreeBuilder
{
  public:
    DeviceKdTreeBuilder(const sycl::float4 *points_ptr, std::size_t point_count, int max_leaf_size,
                        sycl::queue &q)
        : points_ptr_(points_ptr), point_count_(point_count), max_leaf_size_(max_leaf_size),
          delete_node_info_(true)
    {
        const std::size_t n = point_count_;
        num_nodes_ = (n <= static_cast<std::size_t>(max_leaf_size_)) ? 1 : (2 * n - 1);

        splits_ = new DeviceArray<device::kd_tree_builder_detail::SplitInfo>();
        splits_->create(num_nodes_, DEVICE_MEMORY, &q);

        child1_ = new DeviceArray<sycl::int2>();
        child1_->create(num_nodes_, DEVICE_MEMORY, &q);

        parent_ = new DeviceArray<int>();
        parent_->create(num_nodes_, DEVICE_MEMORY, &q);

        aabb_min_ = new DeviceArray<sycl::float4>();
        aabb_min_->create(num_nodes_, DEVICE_MEMORY, &q);

        aabb_max_ = new DeviceArray<sycl::float4>();
        aabb_max_->create(num_nodes_, DEVICE_MEMORY, &q);

        index_x_ = new DeviceArray<int>();
        index_x_->create(point_count_, DEVICE_MEMORY, &q);

        sorted_points_ = new DeviceArray<sycl::float4>();
        sorted_points_->create(point_count_, DEVICE_MEMORY, &q);
    }

    ~DeviceKdTreeBuilder()
    {
        if (delete_node_info_)
        {
            delete child1_;
            delete parent_;
            delete splits_;
            delete aabb_min_;
            delete aabb_max_;
            delete index_x_;
            delete sorted_points_;
        }
    }

    DeviceKdTreeBuilder(const DeviceKdTreeBuilder &) = delete;
    DeviceKdTreeBuilder &operator=(const DeviceKdTreeBuilder &) = delete;

    void releaseTreeOwnership() { delete_node_info_ = false; }

    //! Build a Morton-sorted collapsed Karras radix tree completely on the SYCL device.
    //! All tree buffers reside in DEVICE_MEMORY; the host only reads back a 4-byte
    //! finiteness validation flag.
    void buildTree(sycl::queue &q, sycl::event input_ready_event = {})
    {
        const std::size_t n = point_count_;
        const int n_int = static_cast<int>(n);
        const int max_leaf_size = max_leaf_size_;
        const sycl::float4 *src_points = points_ptr_;

        // 1. Validate finiteness and compute global AABB in a single device reduction.
        DeviceArray<float> bounds_dev;
        bounds_dev.create(6, DEVICE_MEMORY, &q);
        DeviceArray<int> invalid_dev;
        invalid_dev.create(1, DEVICE_MEMORY, &q);

        float *bounds_ptr = bounds_dev.ptr();
        int *invalid_ptr = invalid_dev.ptr();

        sycl::event bounds_event = q.submit(
            [&](sycl::handler &cgh)
            {
                cgh.depends_on(input_ready_event);
                auto min_x_red = sycl::reduction(
                    bounds_ptr + 0, std::numeric_limits<float>::infinity(), sycl::minimum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto min_y_red = sycl::reduction(
                    bounds_ptr + 1, std::numeric_limits<float>::infinity(), sycl::minimum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto min_z_red = sycl::reduction(
                    bounds_ptr + 2, std::numeric_limits<float>::infinity(), sycl::minimum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto max_x_red = sycl::reduction(
                    bounds_ptr + 3, -std::numeric_limits<float>::infinity(), sycl::maximum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto max_y_red = sycl::reduction(
                    bounds_ptr + 4, -std::numeric_limits<float>::infinity(), sycl::maximum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto max_z_red = sycl::reduction(
                    bounds_ptr + 5, -std::numeric_limits<float>::infinity(), sycl::maximum<float>(),
                    sycl::property::reduction::initialize_to_identity{});
                auto invalid_red =
                    sycl::reduction(invalid_ptr, 0, sycl::bit_or<int>(),
                                    sycl::property::reduction::initialize_to_identity{});

                cgh.parallel_for(sycl::range<1>(n), min_x_red, min_y_red, min_z_red, max_x_red,
                                 max_y_red, max_z_red, invalid_red,
                                 [=](sycl::id<1> idx, auto &min_x, auto &min_y, auto &min_z,
                                     auto &max_x, auto &max_y, auto &max_z, auto &inv)
                                 {
                                     const sycl::float4 p = src_points[idx];
                                     if (!(sycl::isfinite(p.x()) && sycl::isfinite(p.y()) &&
                                           sycl::isfinite(p.z())))
                                     {
                                         inv |= 1;
                                     }
                                     else
                                     {
                                         min_x.combine(p.x());
                                         min_y.combine(p.y());
                                         min_z.combine(p.z());
                                         max_x.combine(p.x());
                                         max_y.combine(p.y());
                                         max_z.combine(p.z());
                                     }
                                 });
            });

        int host_invalid = 0;
        q.memcpy(&host_invalid, invalid_ptr, sizeof(host_invalid), bounds_event).wait_and_throw();
        if (host_invalid != 0)
            throw FLANNException("KD-tree oneAPI dataset values must be finite");

        auto *splits_ptr = splits_->ptr();
        sycl::int2 *children_ptr = child1_->ptr();
        int *parent_ptr = parent_->ptr();
        sycl::float4 *aabb_min_ptr = aabb_min_->ptr();
        sycl::float4 *aabb_max_ptr = aabb_max_->ptr();
        int *vind_ptr = index_x_->ptr();
        sycl::float4 *dst_points = sorted_points_->ptr();

        // Fast path: entire dataset fits in a single root leaf.
        if (n <= static_cast<std::size_t>(max_leaf_size))
        {
            q.parallel_for(sycl::range<1>(n),
                           [=](sycl::id<1> idx)
                           {
                               const std::size_t i = idx[0];
                               vind_ptr[i] = static_cast<int>(i);
                               dst_points[i] = src_points[i];
                               if (i == 0)
                               {
                                   children_ptr[0] = sycl::int2(-1, -1);
                                   parent_ptr[0] = -1;
                                   splits_ptr[0].left = 0;
                                   splits_ptr[0].right = n_int;
                                   aabb_min_ptr[0] = sycl::float4(bounds_ptr[0], bounds_ptr[1],
                                                                  bounds_ptr[2], 0.0f);
                                   aabb_max_ptr[0] = sycl::float4(bounds_ptr[3], bounds_ptr[4],
                                                                  bounds_ptr[5], 0.0f);
                               }
                           })
                .wait_and_throw();
            return;
        }

        // 2. Compute isotropic 63-bit Morton codes and initial indices on device.
        DeviceArray<uint64_t> morton_codes;
        morton_codes.create(n, DEVICE_MEMORY, &q);
        uint64_t *morton_ptr = morton_codes.ptr();

        sycl::event morton_event = q.parallel_for(
            sycl::range<1>(n),
            [=](sycl::id<1> idx)
            {
                const std::size_t i = idx[0];
                const sycl::float4 p = src_points[i];
                const float hx = 0.5f * bounds_ptr[3] - 0.5f * bounds_ptr[0];
                const float hy = 0.5f * bounds_ptr[4] - 0.5f * bounds_ptr[1];
                const float hz = 0.5f * bounds_ptr[5] - 0.5f * bounds_ptr[2];
                const float half_max_ext = sycl::fmax(hx, sycl::fmax(hy, hz));
                const uint32_t qx = device::kd_tree_builder_detail::quantize_21_isotropic(
                    p.x(), bounds_ptr[0], half_max_ext);
                const uint32_t qy = device::kd_tree_builder_detail::quantize_21_isotropic(
                    p.y(), bounds_ptr[1], half_max_ext);
                const uint32_t qz = device::kd_tree_builder_detail::quantize_21_isotropic(
                    p.z(), bounds_ptr[2], half_max_ext);
                morton_ptr[i] = device::kd_tree_builder_detail::morton3d_63(qx, qy, qz);
                vind_ptr[i] = static_cast<int>(i);
            });
        morton_event.wait_and_throw();

        // 3. Radix-sort indices by Morton code completely on device via oneDPL.
        auto policy = oneapi::dpl::execution::make_device_policy(q);
        oneapi::dpl::sort_by_key(policy, morton_ptr, morton_ptr + n, vind_ptr);

        // 4. Gather points in Morton order and initialize node arrays on device.
        sycl::event gather_event = q.parallel_for(sycl::range<1>(n), [=](sycl::id<1> idx)
                                                  { dst_points[idx] = src_points[vind_ptr[idx]]; });

        const std::size_t num_nodes = num_nodes_;
        const std::size_t num_internal = n - 1;

        sycl::event init_nodes_event = q.parallel_for(sycl::range<1>(num_nodes),
                                                      [=](sycl::id<1> idx)
                                                      {
                                                          children_ptr[idx] = sycl::int2(-1, -1);
                                                          parent_ptr[idx] = -1;
                                                      });

        // 5. Build collapsed Karras binary radix tree topology in parallel.
        // Internal nodes with (last - first + 1) <= max_leaf_size collapse into leaves.
        sycl::event topology_event = q.submit(
            [&](sycl::handler &cgh)
            {
                cgh.depends_on(init_nodes_event);
                cgh.parallel_for(
                    sycl::range<1>(num_internal),
                    [=](sycl::id<1> idx)
                    {
                        const int i = static_cast<int>(idx[0]);
                        const int delta_next = device::kd_tree_builder_detail::common_prefix_len(
                            morton_ptr, n_int, i, i + 1);
                        const int delta_prev = device::kd_tree_builder_detail::common_prefix_len(
                            morton_ptr, n_int, i, i - 1);
                        const int d = (delta_next > delta_prev) ? 1 : -1;
                        const int delta_min = (d > 0) ? delta_prev : delta_next;

                        int l_max = 2;
                        while (device::kd_tree_builder_detail::common_prefix_len(
                                   morton_ptr, n_int, i, i + l_max * d) > delta_min)
                        {
                            l_max <<= 1;
                        }

                        int l = 0;
                        for (int t = l_max >> 1; t >= 1; t >>= 1)
                        {
                            if (device::kd_tree_builder_detail::common_prefix_len(
                                    morton_ptr, n_int, i, i + (l + t) * d) > delta_min)
                            {
                                l += t;
                            }
                        }

                        const int j = i + l * d;
                        const int first = (i < j) ? i : j;
                        const int last = (i < j) ? j : i;

                        if (last - first + 1 <= max_leaf_size)
                        {
                            splits_ptr[i].left = first;
                            splits_ptr[i].right = last + 1;
                            return;
                        }

                        const int delta_node = device::kd_tree_builder_detail::common_prefix_len(
                            morton_ptr, n_int, first, last);
                        int s = 0;
                        int t = last - first;
                        do
                        {
                            t = (t + 1) >> 1;
                            if (device::kd_tree_builder_detail::common_prefix_len(
                                    morton_ptr, n_int, first, first + s + t) > delta_node)
                            {
                                s += t;
                            }
                        } while (t > 1);

                        const int gamma = first + s;
                        const int left_child = (gamma == first) ? (n_int - 1 + gamma) : gamma;
                        const int right_child =
                            (gamma + 1 == last) ? (n_int - 1 + gamma + 1) : (gamma + 1);

                        children_ptr[i] = sycl::int2(left_child, right_child);
                        parent_ptr[left_child] = i;
                        parent_ptr[right_child] = i;

                        int split_dim = -1;
                        if (delta_node < 64)
                        {
                            const int bit = 63 - delta_node;
                            split_dim = 2 - (bit % 3);
                        }
                        splits_ptr[i].split_dim = split_dim;
                    });
            });

        // 6. Compute exact leaf AABBs and propagate internal AABBs + split planes bottom-up.
        DeviceArray<int> visited_dev;
        visited_dev.create(num_internal, DEVICE_MEMORY, &q);
        int *visited_ptr = visited_dev.ptr();
        sycl::event zero_event = q.fill(visited_ptr, 0, num_internal);

        q.submit(
             [&](sycl::handler &cgh)
             {
                 cgh.depends_on({gather_event, topology_event, zero_event});
                 cgh.parallel_for(
                     sycl::range<1>(num_nodes),
                     [=](sycl::id<1> idx)
                     {
                         const int u = static_cast<int>(idx[0]);
                         // Only active leaves (referenced by an active internal parent) start here.
                         int p = parent_ptr[u];
                         if (p == -1 || children_ptr[u].x() != -1)
                             return;

                         if (u >= n_int - 1)
                         {
                             const int k = u - (n_int - 1);
                             splits_ptr[u].left = k;
                             splits_ptr[u].right = k + 1;
                             const sycl::float4 pt = dst_points[k];
                             aabb_min_ptr[u] = pt;
                             aabb_max_ptr[u] = pt;
                         }
                         else
                         {
                             const int left = splits_ptr[u].left;
                             const int right = splits_ptr[u].right;
                             sycl::float4 lo = dst_points[left];
                             sycl::float4 hi = lo;
                             for (int i = left + 1; i < right; ++i)
                             {
                                 const sycl::float4 pt = dst_points[i];
                                 lo = sycl::fmin(lo, pt);
                                 hi = sycl::fmax(hi, pt);
                             }
                             aabb_min_ptr[u] = lo;
                             aabb_max_ptr[u] = hi;
                         }

                         while (p >= 0)
                         {
                             sycl::atomic_ref<int, sycl::memory_order::acq_rel,
                                              sycl::memory_scope::device,
                                              sycl::access::address_space::global_space>
                                 arrived(visited_ptr[p]);
                             if (arrived.fetch_add(1) == 0)
                                 return;

                             const sycl::int2 ch = children_ptr[p];
                             const sycl::float4 lmin = aabb_min_ptr[ch.x()];
                             const sycl::float4 lmax = aabb_max_ptr[ch.x()];
                             const sycl::float4 rmin = aabb_min_ptr[ch.y()];
                             const sycl::float4 rmax = aabb_max_ptr[ch.y()];

                             aabb_min_ptr[p] = sycl::fmin(lmin, rmin);
                             aabb_max_ptr[p] = sycl::fmax(lmax, rmax);

                             int dim = splits_ptr[p].split_dim;
                             float split_val = 0.0f;
                             if (dim >= 0)
                             {
                                 split_val =
                                     0.5f * device::kd_tree_builder_detail::component(lmax, dim) +
                                     0.5f * device::kd_tree_builder_detail::component(rmin, dim);
                             }
                             else
                             {
                                 const sycl::float4 lc = 0.5f * lmin + 0.5f * lmax;
                                 const sycl::float4 rc = 0.5f * rmin + 0.5f * rmax;
                                 const float dx = rc.x() - lc.x();
                                 const float dy = rc.y() - lc.y();
                                 const float dz = rc.z() - lc.z();
                                 dim = 0;
                                 float best_diff = dx;
                                 if (dy > best_diff)
                                 {
                                     dim = 1;
                                     best_diff = dy;
                                 }
                                 if (dz > best_diff)
                                 {
                                     dim = 2;
                                 }
                                 split_val =
                                     0.5f * device::kd_tree_builder_detail::component(lc, dim) +
                                     0.5f * device::kd_tree_builder_detail::component(rc, dim);
                                 splits_ptr[p].split_dim = dim;
                             }
                             splits_ptr[p].split_val = split_val;

                             p = parent_ptr[p];
                         }
                     });
             })
            .wait_and_throw();
    }

    template <class Distance> friend class KDTreeDpcpp3dIndex;

  protected:
    const sycl::float4 *points_ptr_;
    std::size_t point_count_;
    int max_leaf_size_;
    std::size_t num_nodes_;

    DeviceArray<sycl::int2> *child1_;
    DeviceArray<int> *parent_;
    DeviceArray<device::kd_tree_builder_detail::SplitInfo> *splits_;
    DeviceArray<sycl::float4> *aabb_min_;
    DeviceArray<sycl::float4> *aabb_max_;
    DeviceArray<int> *index_x_;
    DeviceArray<sycl::float4> *sorted_points_;
    bool delete_node_info_;
};

} // namespace flann
#endif // FLANN_KDTREE_DPCPP_BUILDER_H_
