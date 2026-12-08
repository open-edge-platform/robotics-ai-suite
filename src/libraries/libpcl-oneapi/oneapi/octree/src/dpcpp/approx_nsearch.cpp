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
#include "pcl/oneapi/common/sycl_queue.h"
#include "pcl/oneapi/utils/common.h"
#include "pcl/oneapi/utils/sycl_compat.hpp"
#include "utils/approx_nearest_utils.hpp"
#include <assert.h>
#include <sycl/sycl.hpp>

#include <limits>
#include <tuple>

namespace pcl {
namespace oneapi {
namespace device {
namespace appnearest_search {
using PointType = OctreeImpl::PointType;

struct Batch {
  const PointType* queries;

  const int* indices;
  const float* points;
  int points_step; // elem step

  OctreeGlobalWithBox octree;

  int queries_num;
  mutable int* output;
  mutable float* sqr_distance;
};

struct KernelPolicy {
  enum {
    CTA_SIZE = 16,

    LOG_WARP_SIZE = 4,
    WARP_SIZE = 1 << LOG_WARP_SIZE,
    WARPS_COUNT = CTA_SIZE / WARP_SIZE,
  };
};

struct Warp_appNearestSearch {
public:
  const Batch& batch;

  int query_index;
  sycl::float3 query = {0.0f, 0.0f, 0.0f};
  int result_idx = 0;
  float sqr_dist = 0.0f;

  PCL_ONEAPI_ALWAYS_INLINE
  Warp_appNearestSearch(const Batch& batch_arg, int query_index_arg)
  : batch(batch_arg), query_index(query_index_arg)
  {}

  PCL_ONEAPI_ALWAYS_INLINE void
  launch(bool active, sycl::nd_item<1>& item_ct1)
  {
    int node_idx = -1;
    if (active) {
      PointType q = batch.queries[query_index];
      query = sycl::float3(q.x(), q.y(), q.z());

      const sycl::float3& minp = batch.octree.minp;
      const sycl::float3& maxp = batch.octree.maxp;

      node_idx = pcl::oneapi::device::findNode(minp, maxp, query, batch.octree.nodes);
    }

    processNode(node_idx, item_ct1);

    if (active) {
      batch.output[query_index] = batch.indices[result_idx];
      batch.sqr_distance[query_index] = sqr_dist;
    }
  }

private:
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
  processNode(const int node_idx, sycl::nd_item<1>& item_ct1)
  {

    int mask = sycl::reduce_over_group(
        item_ct1.get_sub_group(),
        (0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
                node_idx != -1
            ? (0x1 << item_ct1.get_sub_group().get_local_linear_id())
            : 0,
        sycl::plus<>());

    while (mask) {
      const unsigned int laneId = item_ct1.get_sub_group().get_local_id()[0];
      const int active_lane = __ffs(mask) - 1; //[0..31]
      mask &= ~(1 << active_lane);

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

      // broadcast warp_query
      const sycl::float3 active_query = sycl::float3(
          sycl::select_from_group(item_ct1.get_sub_group(), query.x(), active_lane),
          sycl::select_from_group(item_ct1.get_sub_group(), query.y(), active_lane),
          sycl::select_from_group(item_ct1.get_sub_group(), query.z(), active_lane));

      const auto nearestPoint = NearestWarpKernel<KernelPolicy::CTA_SIZE>(
          beg, batch.points_step, end - beg, active_query, item_ct1);

      if (active_lane == laneId) {
        result_idx = beg + nearestPoint.first;
        sqr_dist = nearestPoint.second;
      }
    }
  }

  template <int CTA_SIZE>
  std::pair<int, float>
  NearestWarpKernel(const int beg,
                    const int field_step,
                    const int length,
                    const sycl::float3& active_query,
                    sycl::nd_item<1>& item_ct1)

  {
    int index = 0;
    float dist_squared = std::numeric_limits<float>::max();

    // serial step
    int laneId = item_ct1.get_sub_group().get_local_id()[0];
    for (int idx = laneId; idx < length; idx += KernelPolicy::WARP_SIZE) {
      const float dx = batch.points[beg + idx] - active_query.x();
      const float dy = batch.points[beg + idx + field_step] - active_query.y();
      const float dz = batch.points[beg + idx + field_step * 2] - active_query.z();

      const float d2 = dx * dx + dy * dy + dz * dz;

      if (dist_squared > d2) {
        dist_squared = d2;
        index = idx;
      }
    }

    // find minimum distance among warp threads
    constexpr unsigned FULL_MASK = 0xFFFFFFFF;
    static_assert(KernelPolicy::WARP_SIZE <= 8 * sizeof(FULL_MASK),
                  "WARP_SIZE exceeds size of bit_offset.");

    for (unsigned int bit_offset = KernelPolicy::WARP_SIZE / 2; bit_offset > 0;
         bit_offset /= 2) {
      const float next =
          sycl::shift_group_left(item_ct1.get_sub_group(), dist_squared, bit_offset);
      const int next_index =
          sycl::shift_group_left(item_ct1.get_sub_group(), index, bit_offset);

      if (dist_squared > next) {
        dist_squared = next;
        index = next_index;
      }
    }

    // retrieve index and distance
    index = sycl::select_from_group(item_ct1.get_sub_group(), index, 0);
    dist_squared = sycl::select_from_group(item_ct1.get_sub_group(), dist_squared, 0);

    return {index, dist_squared};
  }
};

void
KernelAN(const Batch& batch, sycl::nd_item<1>& item_ct1)
{
  const int query_index = item_ct1.get_global_linear_id();

  const bool active = query_index < batch.queries_num;

  if (sycl::all_of_group(
          item_ct1.get_sub_group(),
          (~0xFFFFFFFF & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) ||
              active == false))
    return;

  Warp_appNearestSearch search(batch, query_index);
  search.launch(active, item_ct1);
}

} // namespace appnearest_search
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::OctreeImpl::approxNearestSearch(
    const Queries& queries,
    NeighborIndices& results,
    BatchResultSqrDists& sqr_distance) const
{
  using BatchType = pcl::oneapi::device::appnearest_search::Batch;

  BatchType batch;
  batch.indices = indices;
  batch.octree = octreeGlobal;

  batch.queries_num = (int)queries.size();
  batch.output = results.data;
  batch.sqr_distance = sqr_distance;

  batch.points = points_sorted;
  batch.points_step = (int)points_sorted.elem_step();
  batch.queries = queries;

  int block = pcl::oneapi::device::appnearest_search::KernelPolicy::CTA_SIZE;
  int grid = (batch.queries_num + block - 1) / block;

  getQueue()
      .submit([&](sycl::handler& cgh) {
        cgh.parallel_for(sycl::nd_range(sycl::range<1>(grid) * sycl::range<1>(block),
                                        sycl::range<1>(block)),
                         [=](sycl::nd_item<1> item_ct1) [[sycl::reqd_sub_group_size(
                             appnearest_search::KernelPolicy::WARP_SIZE)]] {
                           pcl::oneapi::device::appnearest_search::KernelAN(batch,
                                                                            item_ct1);
                         });
      })
      .wait();
}
