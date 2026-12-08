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
#include <sycl/sycl.hpp>

#include <limits>
#include <tuple>

#define BOUND_CHECK

namespace pcl {
namespace oneapi {
namespace device {
namespace knn_search {
using PointType = OctreeImpl::PointType;

struct Batch {
  const PointType* queries;

  int k;

  const int* indices;

  // X1 X2 X3 X4 ..
  // Y1 Y2 Y3 Y4 ..
  // Z1 Z2 Z3 Z4 ..
  const float* points;
  int points_step; // elem step

  OctreeGlobalWithBox octree;

  int queries_num;
  mutable int* output;
  mutable int* sizes;
  mutable float* sqr_distances;
};

struct KernelPolicyGPU {
  enum {
    CTA_SIZE = 128,
  };
};

struct KernelPolicyCPU {
  enum {
    CTA_SIZE = 1,
  };
};

struct Warp_knnSearch {
public:
  using OctreeIterator = OctreeIteratorDeviceNS;

  const Batch& batch;

  int query_index;
  sycl::float3 query;

  int candidate_cnt;
  float candidate_max_dist;
  int candidate_replace;

  OctreeIterator iterator;

  PCL_ONEAPI_ALWAYS_INLINE
  Warp_knnSearch(const Batch& batch_arg, const int query_index_arg)
  : batch(batch_arg)
  , query_index(query_index_arg)
  , query(sycl::float3(0.0f, 0.0f, 0.0f))
  , candidate_cnt(0)
  , candidate_max_dist(0.0f)
  , candidate_replace(0)
  , iterator(batch.octree)
  {}

  PCL_ONEAPI_ALWAYS_INLINE void
  launch(bool active)
  {
    if (active) {
      PointType q = batch.queries[query_index];
      query = sycl::float3(q.x(), q.y(), q.z());
    }
    else
      query_index = -1;

    while (active) {
      int leaf = -1;

      if (active)
        leaf = examineNode(iterator);

      processLeaf(leaf);

      active = active && iterator.level >= 0;
    }

    if (query_index != -1) {
      if (batch.sizes)
        batch.sizes[query_index] = batch.k;
    }
  }

private:
  PCL_ONEAPI_ALWAYS_INLINE int
  examineNode(OctreeIterator& iterator)
  {
    const int node_idx = *iterator;

#ifdef BOUND_CHECK
    // bound check may affect performance, with small points inputs, without bound
    // check performance may get a little better, but with large points like 167198
    // points, without bound check performance will be much worse.
    if (candidate_cnt == batch.k) {
      float max_dist_sqrt = sycl::sqrt(candidate_max_dist);
      const int code = batch.octree.codes[node_idx];

      sycl::float3 node_minp = batch.octree.minp;
      sycl::float3 node_maxp = batch.octree.maxp;

      calcBoundingBox(iterator.level, code, node_minp, node_maxp);

      // if true, take nothing, and go to next
      if (checkIfNodeOutsideSphere(node_minp, node_maxp, query, max_dist_sqrt)) {
        ++iterator;
        return -1;
      }
    }
#endif

    // need to go to next level
    const int node = batch.octree.nodes[node_idx];
    const int children_mask = node & 0xFF;
    const bool isLeaf = children_mask == 0;

    if (isLeaf) {
      ++iterator;
      return node_idx;
    }

    // goto next level
    const int first = node >> 8;
    const int len = sycl::popcount(children_mask);
    iterator.gotoNextLevel(first, len);
    return -1;
  };

  PCL_ONEAPI_ALWAYS_INLINE void
  processLeaf(const int node_idx)
  {
    if (node_idx == -1)
      return;

    int fbeg = 0, fend = 0;
    fbeg = batch.octree.begs[node_idx];
    fend = batch.octree.ends[node_idx];

    NearestWarpKernel(fbeg, batch.points_step, fend - fbeg, query);
  }

  void
  NearestWarpKernel(const int beg,
                    const int field_step,
                    const int length,
                    const sycl::float3& active_query)

  {
    int k = batch.k;

    // serial step
    for (int idx = 0; idx < length; idx++) {
      const float dx = batch.points[beg + idx] - active_query.x();
      const float dy = batch.points[beg + idx + field_step] - active_query.y();
      const float dz = batch.points[beg + idx + field_step * 2] - active_query.z();

      const float d2 = dx * dx + dy * dy + dz * dz;

      if (candidate_cnt < k) {
        // first k points as candidates
        if (query_index != -1) {
          batch.output[query_index * k + candidate_cnt] = batch.indices[beg + idx];
          batch.sqr_distances[query_index * k + candidate_cnt] = d2;

          candidate_cnt++;
        }

        //  when candidates count first reach to k, find candidate with max dist
        //  and keep its position.
        if (candidate_cnt == k) {
          candidate_max_dist = batch.sqr_distances[query_index * k];
          candidate_replace = 0;

          for (int i = 0; i < k; i++) {
            if (batch.sqr_distances[query_index * k + i] > candidate_max_dist) {
              candidate_max_dist = batch.sqr_distances[query_index * k + i];
              candidate_replace = i;
            }
          }
        }
      }
      else if (d2 < candidate_max_dist) {
        if (query_index != -1) {
          batch.output[query_index * k + candidate_replace] = batch.indices[beg + idx];
          batch.sqr_distances[query_index * k + candidate_replace] = d2;
        }

        // calculate candidate with max dist again, and keep its position.
        candidate_max_dist = batch.sqr_distances[query_index * k];
        candidate_replace = 0;

        for (int i = 0; i < k; i++) {
          if (batch.sqr_distances[query_index * k + i] > candidate_max_dist) {
            candidate_max_dist = batch.sqr_distances[query_index * k + i];
            candidate_replace = i;
          }
        }
      }
    }
  }
};

void
KernelKNN(const Batch& batch, sycl::nd_item<1>& item_ct1)
{
  const int query_index = item_ct1.get_global_linear_id();

  const bool active = query_index < batch.queries_num;

  Warp_knnSearch search(batch, query_index);
  search.launch(active);
}

} // namespace knn_search
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::OctreeImpl::nearestKSearchBatch(
    const Queries& queries,
    int k,
    NeighborIndices& results,
    BatchResultSqrDists& sqr_distances) const
{
  using BatchType = pcl::oneapi::device::knn_search::Batch;

  BatchType batch;
  batch.octree = octreeGlobal;
  batch.indices = indices;

  batch.queries_num = (int)queries.size();
  batch.queries = queries;

  batch.output = results.data;
  batch.sizes = results.sizes;
  batch.sqr_distances = sqr_distances;

  batch.points = points_sorted;
  batch.points_step = points_sorted.step() / points_sorted.elem_size;

  batch.k = k;

  int block;

  sycl::queue& queue = getQueue();
  if (queue.get_device().is_gpu())
    block = pcl::oneapi::device::knn_search::KernelPolicyGPU::CTA_SIZE;
  else
    block = pcl::oneapi::device::knn_search::KernelPolicyCPU::CTA_SIZE;

  int grid = (batch.queries_num + block - 1) / block;

  queue
      .submit([&](sycl::handler& cgh) {
        cgh.parallel_for(sycl::nd_range(sycl::range<1>(grid) * sycl::range<1>(block),
                                        sycl::range<1>(block)),
                         [=](sycl::nd_item<1> item_ct1) {
                           pcl::oneapi::device::knn_search::KernelKNN(batch, item_ct1);
                         });
      })
      .wait();
}
