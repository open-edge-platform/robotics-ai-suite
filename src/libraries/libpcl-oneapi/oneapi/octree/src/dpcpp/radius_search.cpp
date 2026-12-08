/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2011, Willow Garage, Inc.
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
 *   * Neither the name of Willow Garage, Inc. nor the names of its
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
 *  Author: Anatoly Baskeheev, Itseez Ltd, (myname.mysurname@mycompany.com)
 */

#include "internal.hpp"
#include "octree_iterator.hpp"
#include "pcl/oneapi/common/sycl_queue.h"
#include "pcl/oneapi/utils/common.h"
#include "pcl/oneapi/utils/device/warp.hpp"
#include "utils/boxutils.hpp"
#include "utils/copygen.hpp"
#include "utils/scan_block.hpp"
#include <sycl/sycl.hpp>

namespace pcl {
namespace oneapi {
namespace device {
using PointType = OctreeImpl::PointType;

template <typename RadiusStrategy, typename FetchStrategy>
struct Batch : public RadiusStrategy, public FetchStrategy {
  const int* indices;
  PtrStep<float> points;
  OctreeGlobalWithBox octree;

  int max_results;
  mutable int* output;
  mutable int* output_sizes;
};

struct DirectQuery {
  PtrSz<PointType> queries;
  PCL_ONEAPI_ALWAYS_INLINE sycl::float3
  fetch(const int query_index) const
  {
    const PointType& q = queries.data[query_index];
    return sycl::float3(q.x(), q.y(), q.z());
  }
};

struct IndicesQuery : public DirectQuery {
  const int* queries_indices;
  PCL_ONEAPI_ALWAYS_INLINE sycl::float3
  fetch(const int query_index) const
  {
    const PointType& q = queries[queries_indices[query_index]];
    return sycl::float3(q.x(), q.y(), q.z());
  }
};

struct SharedRadius {
  float radius;
  PCL_ONEAPI_ALWAYS_INLINE float
  getRadius(const int /*index*/) const
  {
    return radius;
  }
};

struct IndividualRadius {
  const float* radiuses;
  PCL_ONEAPI_ALWAYS_INLINE float
  getRadius(const int index) const
  {
    return radiuses[index];
  }
};

struct KernelPolicy {
  enum {
    CTA_SIZE = 16,

    WARP_SIZE = CTA_SIZE,
    WARPS_COUNT = CTA_SIZE / WARP_SIZE,

    MAX_LEVELS_PLUS_ROOT = 11,

    CHECK_FLAG = 1 << 31
    // CHECK_FLAG = 1 << 15

  };

  struct SmemStorage {
    volatile int per_warp_buffer[WARPS_COUNT];
    volatile int cta_buffer[CTA_SIZE];
  };
};

template <typename BatchType>
struct Warp_radiusSearch {
public:
  using OctreeIterator = OctreeIteratorDeviceNS;

  const BatchType& batch;
  OctreeIterator iterator;

  int found_count;
  int query_index;
  sycl::float3 query;
  float radius;

  PCL_ONEAPI_ALWAYS_INLINE
  Warp_radiusSearch(const BatchType& batch_arg, const int query_index_arg)
  : batch(batch_arg)
  , iterator(/**/ batch.octree /*storage.paths*/)
  , found_count(0)
  , query_index(query_index_arg)
  , radius(0.0f)
  {}

  PCL_ONEAPI_ALWAYS_INLINE void
  launch(bool active, sycl::nd_item<1>& item_ct1, KernelPolicy::SmemStorage* storage)
  {
    if (active) {
      query = batch.fetch(query_index);
      radius = batch.getRadius(query_index);
    }
    else
      query_index = -1;

    while (sycl::any_of_group(
        item_ct1.get_sub_group(),
        (0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
            active)) {
      int leaf = -1;

      if (active)
        leaf = examineNode(iterator);

      processLeaf(leaf, item_ct1, storage);

      active = active && iterator.level >= 0 && found_count < batch.max_results;
    }

    if (query_index != -1)
      batch.output_sizes[query_index] = found_count;
  }

private:
  PCL_ONEAPI_ALWAYS_INLINE int
  examineNode(OctreeIterator& iterator)
  {
    const int node_idx = *iterator;
    const int code = batch.octree.codes[node_idx];

    sycl::float3 node_minp = batch.octree.minp;
    sycl::float3 node_maxp = batch.octree.maxp;
    calcBoundingBox(iterator.level, code, node_minp, node_maxp);

    // if true, take nothing, and go to next
    if (checkIfNodeOutsideSphere(node_minp, node_maxp, query, radius)) {
      ++iterator;
      return -1;
    }

    if (checkIfNodeInsideSphere(node_minp, node_maxp, query, radius)) {
      ++iterator;
      return node_idx; // return node to copy
    }

    // need to go to next level
    const int node = batch.octree.nodes[node_idx];
    const int children_mask = node & 0xFF;
    const bool isLeaf = children_mask == 0;

    if (isLeaf) {
      ++iterator;
      return (node_idx | KernelPolicy::CHECK_FLAG); // return node to check
    }

    // goto next level
    const int first = node >> 8;
    const int len = sycl::popcount(children_mask);
    iterator.gotoNextLevel(first, len);
    return -1;
  };

  PCL_ONEAPI_ALWAYS_INLINE int
  __ffs(int v)
  {
    static const int MultiplyDeBruijnBitPosition[32] = {
        0,  1,  28, 2,  29, 14, 24, 3, 30, 22, 20, 15, 25, 17, 4,  8,
        31, 27, 13, 23, 21, 19, 16, 7, 26, 12, 18, 6,  11, 5,  10, 9};
    if (v == 0) {
      return 0;
    }
    else {
      return 1 +
             MultiplyDeBruijnBitPosition[((uint32_t)((v & -v) * 0x077CB531U)) >> 27];
    }
  };

  PCL_ONEAPI_ALWAYS_INLINE void
  processLeaf(int leaf, sycl::nd_item<1>& item_ct1, KernelPolicy::SmemStorage* storage)
  {
    int mask = sycl::reduce_over_group(
        item_ct1.get_sub_group(),
        (0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
                leaf != -1
            ? (0x1 << item_ct1.get_sub_group().get_local_linear_id())
            : 0,
        sycl::plus<>());

    while (mask) {
      const unsigned int laneId = item_ct1.get_sub_group().get_local_linear_id();
      int active_lane = __ffs(mask) - 1; //[0..31]

      mask &= ~(1 << active_lane);

      // broadcast active_found_count
      const int active_found_count =
          select_from_group(item_ct1.get_sub_group(), found_count, active_lane);

      const int node_idx = leaf & ~KernelPolicy::CHECK_FLAG;

      // broadcast beg and end
      int fbeg = 0, fend = 0;
      if (active_lane == laneId) {
        fbeg = batch.octree.begs[node_idx];
        fend = batch.octree.ends[node_idx];
      }
      const int beg =
          sycl::select_from_group(item_ct1.get_sub_group(), fbeg, active_lane);
      const int end =
          sycl::select_from_group(item_ct1.get_sub_group(), fend, active_lane);

      // broadcast active_query_index
      const int active_query_index =
          sycl::select_from_group(item_ct1.get_sub_group(), query_index, active_lane);

      int length = end - beg;

      int* out =
          batch.output + active_query_index * batch.max_results + active_found_count;
      const int length_left = batch.max_results - active_found_count;

      const int test = sycl::any_of_group(
          item_ct1.get_sub_group(),
          (0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
              active_lane == laneId && (leaf & KernelPolicy::CHECK_FLAG));

      if (test) {
        // broadcast warp_radius
        const float radius2 = sycl::select_from_group(
            item_ct1.get_sub_group(), radius * radius, active_lane);

        // broadcast warp_query
        const sycl::float3 active_query = sycl::float3(
            sycl::select_from_group(item_ct1.get_sub_group(), query.x(), active_lane),
            sycl::select_from_group(item_ct1.get_sub_group(), query.y(), active_lane),
            sycl::select_from_group(item_ct1.get_sub_group(), query.z(), active_lane));

        length = TestWarpKernel(
            beg, active_query, radius2, length, out, length_left, item_ct1, storage);
      }
      else {
        length = sycl::min(length, length_left);
        for (int index = laneId; index < length; index += KernelPolicy::WARP_SIZE)
          out[index] = batch.indices[beg + index];
      }

      if (active_lane == laneId)
        found_count += length;
    }
  }

  PCL_ONEAPI_ALWAYS_INLINE int
  TestWarpKernel(const int beg,
                 const sycl::float3& active_query,
                 const float radius2,
                 const int length,
                 int* out,
                 const int length_left,
                 sycl::nd_item<1>& item_ct1,
                 KernelPolicy::SmemStorage* storage)
  {
    unsigned int idx = item_ct1.get_sub_group().get_local_linear_id();
    const int last_threadIdx =
        item_ct1.get_local_linear_id() - idx + KernelPolicy::WARP_SIZE - 1;

    int total_new = 0;

    for (;;) {
      int take = 0;

      if (idx < length) {
        const float dx = batch.points.ptr(0)[beg + idx] - active_query.x();
        const float dy = batch.points.ptr(1)[beg + idx] - active_query.y();
        const float dz = batch.points.ptr(2)[beg + idx] - active_query.z();

        const float d2 = dx * dx + dy * dy + dz * dz;

        if (d2 < radius2)
          take = 1;
      }

      storage->cta_buffer[item_ct1.get_local_linear_id()] = take;

      const int offset = scan_warp<exclusive>(storage->cta_buffer, item_ct1);

      // ensure that we copy
      const bool out_of_bounds = (offset + total_new) >= length_left;

      if (take && !out_of_bounds)
        out[offset] = batch.indices[beg + idx];

      const int new_nodes = storage->cta_buffer[last_threadIdx];

      idx += KernelPolicy::WARP_SIZE;

      total_new += new_nodes;
      out += new_nodes;

      if (sycl::all_of_group(
              item_ct1.get_sub_group(),
              (~0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) ||
                  idx >= length) ||
          sycl::any_of_group(
              item_ct1.get_sub_group(),
              (0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
                  out_of_bounds) ||
          total_new == length_left)
        break;
    }
    return sycl::min(total_new, length_left);
  }
};
// Larry
template <typename BatchType>
void
KernelRS(const BatchType& batch,
         sycl::nd_item<1>& item_ct1,
         sycl::local_ptr<KernelPolicy::SmemStorage>& storage)
{
  const int query_index = item_ct1.get_global_linear_id();

  const bool active = query_index < batch.queries.size;

  if (sycl::all_of_group(
          item_ct1.get_sub_group(),
          (~0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) ||
              active == false))
    return;

  Warp_radiusSearch<BatchType> search(batch, query_index);
  search.launch(active, item_ct1, storage);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

template <typename BatchType>
void
pcl::oneapi::device::OctreeImpl::radiusSearchEx(BatchType& batch,
                                                const Queries& queries,
                                                NeighborIndices& results)
{
  batch.indices = indices;
  batch.octree = octreeGlobal;

  batch.max_results = results.max_elems;
  batch.output = results.data;
  batch.output_sizes = results.sizes;

  batch.points = points_sorted;
  cudaSafeCall(0);

  int block = KernelPolicy::CTA_SIZE;
  int grid = divUp((int)batch.queries.size, block);
  sycl::queue& q_ct1 = getQueue();

  q_ct1
      .submit([&](sycl::handler& cgh) {
        sycl::local_accessor<KernelPolicy::SmemStorage, 0> storage_acc_ct1(cgh);

        cgh.parallel_for(sycl::nd_range<1>(sycl::range<1>(grid) * sycl::range<1>(block),
                                           sycl::range<1>(block)),
                         [=](sycl::nd_item<1> item_ct1)
                             [[sycl::reqd_sub_group_size(KernelPolicy::WARP_SIZE)]] {
                               sycl::local_ptr<KernelPolicy::SmemStorage> storage_ptr =
                                   storage_acc_ct1;
                               KernelRS(batch, item_ct1, storage_ptr);
                             });
      })
      .wait();
}

void
pcl::oneapi::device::OctreeImpl::radiusSearch(const Queries& queries,
                                              float radius,
                                              NeighborIndices& results)
{
  using BatchType = Batch<SharedRadius, DirectQuery>;

  BatchType batch;
  batch.radius = radius;
  batch.queries = queries;
  radiusSearchEx(batch, queries, results);
}

void
pcl::oneapi::device::OctreeImpl::radiusSearch(const Queries& queries,
                                              const Radiuses& radiuses,
                                              NeighborIndices& results)
{
  using BatchType = Batch<IndividualRadius, DirectQuery>;

  BatchType batch;
  batch.radiuses = radiuses;
  batch.queries = queries;
  radiusSearchEx(batch, queries, results);
}

void
pcl::oneapi::device::OctreeImpl::radiusSearch(const Queries& queries,
                                              const Indices& indices,
                                              float radius,
                                              NeighborIndices& results)
{
  using BatchType = Batch<SharedRadius, IndicesQuery>;

  BatchType batch;
  batch.radius = radius;

  batch.queries = queries;
  batch.queries_indices = indices;
  batch.queries.size = indices.size();

  radiusSearchEx(batch, queries, results);
}
