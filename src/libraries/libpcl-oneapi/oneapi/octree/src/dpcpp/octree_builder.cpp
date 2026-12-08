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

#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif
#include "internal.hpp"
#include "pcl/oneapi/common/sycl_queue.h"
#include "pcl/oneapi/utils/common.h"
#include "pcl/oneapi/utils/device/algorithm.hpp"
#include "pcl/oneapi/utils/device/funcattrib.hpp"
#include "pcl/oneapi/utils/device/static_check.hpp"
#include "utils/morton.hpp"
#include "utils/scan_block.hpp"
#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <oneapi/dpl/numeric>
#include <sycl/sycl.hpp>

#include <cfloat>

using namespace pcl::oneapi;
using namespace std;
namespace dpl = oneapi::dpl;
// using namespace thrust;

namespace pcl {
namespace oneapi {
namespace device {
template <typename PointType>
struct SelectMinPoint {
  PCL_ONEAPI_ALWAYS_INLINE PointType
  operator()(const PointType& e1, const PointType& e2) const
  {
    PointType result;
    result.x() = sycl::fmin(e1.x(), e2.x());
    result.y() = sycl::fmin(e1.y(), e2.y());
    result.z() = sycl::fmin(e1.z(), e2.z());
    return result;
  }
};

template <typename PointType>
struct SelectMaxPoint {
  PCL_ONEAPI_ALWAYS_INLINE PointType
  operator()(const PointType& e1, const PointType& e2) const
  {
    PointType result;
    result.x() = sycl::fmax(e1.x(), e2.x());
    result.y() = sycl::fmax(e1.y(), e2.y());
    result.z() = sycl::fmax(e1.z(), e2.z());
    return result;
  }
};

template <typename PointType>
struct PointType_to_tuple {
  PCL_ONEAPI_ALWAYS_INLINE std::tuple<float, float, float>
  operator()(const PointType& arg) const
  {
    std::tuple<float, float, float> res;
    std::get<0>(res) = arg.x();
    std::get<1>(res) = arg.y();
    std::get<2>(res) = arg.z();
    return res;
  }
};
} // namespace device
} // namespace oneapi
} // namespace pcl
namespace pcl {
namespace oneapi {
namespace device {
const static int max_points_per_leaf = 96;

enum {
  GRID_SIZE = 1,
  // The number of work-items in each dimension of a work-group cannot
  // exceed {512, 512, 512} for Intel Tiger Lake CPU.
  CTA_SIZE = 512,
  STRIDE = CTA_SIZE,

  LEVEL_BITS_NUM = 3,
  ARITY = 1 << LEVEL_BITS_NUM
};

struct SingleStepBuild {
  const int* codes;
  int points_number;
  mutable OctreeGlobal octree;

  PCL_ONEAPI_ALWAYS_INLINE int
  FindCells(int task, int level, int cell_begs[], char cell_code[]) const
  {
    int cell_count = 0;

    int beg = octree.begs[task];
    int end = octree.ends[task];

    if (end - beg < max_points_per_leaf) {
      // cell_count == 0;
    }
    else {
      int cur_code = Morton::extractLevelCode(codes[beg], level);

      cell_begs[cell_count] = beg;
      cell_code[cell_count] = cur_code;
      ++cell_count;

      int last_code = Morton::extractLevelCode(codes[end - 1], level);

      if (last_code == cur_code) {
        cell_begs[cell_count] = end;
      }
      else {
        for (;;) {
          int search_code = cur_code + 1;
          if (search_code == 8) {
            cell_begs[cell_count] = end;
            break;
          }

          int morton_code = Morton::shiftLevelCode(search_code, level);
          int pos =
              lower_bound(
                  codes + beg, codes + end, morton_code, CompareByLevelCode(level)) -
              codes;

          if (pos == end) {
            cell_begs[cell_count] = end;
            break;
          }
          cur_code = Morton::extractLevelCode(codes[pos], level);

          cell_begs[cell_count] = pos;
          cell_code[cell_count] = cur_code;
          ++cell_count;
          beg = pos;
        }
      }
    }
    return cell_count;
  }

  PCL_ONEAPI_ALWAYS_INLINE void
  operator()(sycl::nd_item<1> item_ct1,
             int* nodes_num,
             int* tasks_beg,
             int* tasks_end,
             int* total_new,
             volatile int* offsets) const
  {
    // 32 is a performance penalty step for search
    Static<(max_points_per_leaf % 32) == 0>::check();

    if (item_ct1.get_local_id(0) == 0) {
      // init root
      octree.codes[0] = 0;
      octree.nodes[0] = 0;
      octree.begs[0] = 0;
      octree.ends[0] = points_number;
      octree.parent[0] = -1;

      // init shared
      *nodes_num = 1;
      *tasks_beg = 0;
      *tasks_end = 1;
      *total_new = 0;
    }

    int level = 0;

    int cell_begs[ARITY + 1];
    char cell_code[ARITY];

    sycl::group_barrier(item_ct1.get_group());

    while (*tasks_beg < *tasks_end && level < Morton::levels) {
      int task_count = *tasks_end - *tasks_beg;

      int iters = divUp(task_count, CTA_SIZE);

      int task = *tasks_beg + item_ct1.get_local_id(0);

      //__syncthreads(); // extra??

      for (int it = 0; it < iters; ++it, task += STRIDE) {
        int cell_count =
            (task < *tasks_end) ? FindCells(task, level, cell_begs, cell_code) : 0;

        offsets[item_ct1.get_local_id(0)] = cell_count;
        sycl::group_barrier(item_ct1.get_group());

        scan_block<pcl::oneapi::device::exclusive>(offsets, item_ct1);

        //__syncthreads();  //because sync is inside the scan above

        if (task < *tasks_end) {
          if (cell_count > 0) {
            int parent_code_shifted = octree.codes[task] << LEVEL_BITS_NUM;
            int offset = *nodes_num + offsets[item_ct1.get_local_id(0)];

            int mask = 0;
            for (int i = 0; i < cell_count; ++i) {
              octree.begs[offset + i] = cell_begs[i];
              octree.ends[offset + i] = cell_begs[i + 1];
              octree.codes[offset + i] = parent_code_shifted + cell_code[i];
              octree.nodes[offset + i] = 0;
              octree.parent[offset + i] = task;
              mask |= (1 << cell_code[i]);
            }
            octree.nodes[task] = (offset << 8) + mask;
          }
          else
            octree.nodes[task] = 0;
        }

        sycl::group_barrier(item_ct1.get_group());
        if (item_ct1.get_local_id(0) == CTA_SIZE - 1) {
          *total_new += cell_count + offsets[item_ct1.get_local_id(0)];
          *nodes_num += cell_count + offsets[item_ct1.get_local_id(0)];
        }
        sycl::group_barrier(item_ct1.get_group());

      } /* for(int it = 0; it < iters; ++it, task += STRIDE) */

      //__syncthreads(); //extra ??

      if (item_ct1.get_local_id(0) == CTA_SIZE - 1) {
        *tasks_beg = *tasks_end;
        *tasks_end += *total_new;
        *total_new = 0;
      }
      ++level;
      sycl::group_barrier(item_ct1.get_group());
    }

    if (item_ct1.get_local_id(0) == CTA_SIZE - 1)
      *octree.nodes_num = *nodes_num;
  }
};

void
singleStepKernel(const SingleStepBuild ssb,
                 sycl::nd_item<1> item_ct1,
                 sycl::local_ptr<int>& nodes_num,
                 sycl::local_ptr<int>& tasks_beg,
                 sycl::local_ptr<int>& tasks_end,
                 sycl::local_ptr<int>& total_new,
                 sycl::local_ptr<volatile int>& offsets)
{
  ssb(item_ct1, nodes_num, tasks_beg, tasks_end, total_new, offsets);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::OctreeImpl::build()
{
  sycl::queue& q_ct1 = getQueue();
  using namespace pcl::oneapi::device;
  host_octree.downloaded = false;

  int points_num = (int)points.size();

  // allocatations
  {
    // ScopeTimer timer("new_allocs");
    //+1 codes               * points_num * sizeof(int)
    //+1 indices             * points_num * sizeof(int)
    //+1 octreeGlobal.nodes  * points_num * sizeof(int)

    //+1 octreeGlobal.codes  * points_num * sizeof(int)
    //+1 octreeGlobal.begs   * points_num * sizeof(int)
    //+1 octreeGlobal.ends   * points_num * sizeof(int)

    //+1 octreeGlobal.parent * points_num * sizeof(int)

    //+3 points_sorted       * points_num * sizeof(float)
    //==
    // 10 rows

    // left
    // octreeGlobal.nodes_num * 1 * sizeof(int)
    //==
    //  3 * sizeof(int) => +1 row

    const int transaction_size = 128 / sizeof(int);
    int cols = std::max<int>(points_num, transaction_size * 4);
    int rows = 10 + 1; // = 13
                       //
    storage.create(rows, cols, &q_ct1);

    codes = DeviceArray<int>(storage.ptr(0), points_num);
    indices = DeviceArray<int>(storage.ptr(1), points_num);

    octreeGlobal.nodes = storage.ptr(2);
    octreeGlobal.codes = storage.ptr(3);
    octreeGlobal.begs = storage.ptr(4);
    octreeGlobal.ends = storage.ptr(5);
    octreeGlobal.parent = storage.ptr(6);

    octreeGlobal.nodes_num = storage.ptr(7);

    points_sorted = DeviceArray2D<float>(3, points_num, storage.ptr(8), storage.step());
  }
  {
    // ScopeTimer timer("reduce-morton-sort-permutations");
    PointType* beg(points.ptr());
    PointType* end = beg + points.size();

    {
      PointType atmax, atmin;
      atmax.x() = atmax.y() = atmax.z() = FLT_MAX;
      atmin.x() = atmin.y() = atmin.z() = -FLT_MAX;
      atmax.w() = atmin.w() = 0;

      // ScopeTimer timer("reduce");
      PointType minp = std::reduce( // dpl::execution::make_device_policy(q_ct1),
          beg,
          end,
          atmax,
          SelectMinPoint<PointType>());
      PointType maxp = std::reduce( // dpl::execution::make_device_policy(q_ct1),
          beg,
          end,
          atmin,
          SelectMaxPoint<PointType>());

      octreeGlobal.minp = sycl::float3(minp.x(), minp.y(), minp.z());
      octreeGlobal.maxp = sycl::float3(maxp.x(), maxp.y(), maxp.z());
    }

    int* codes_beg = codes.ptr();
    int* codes_end = codes_beg + codes.size();
    {
      // Turn off using oneDPL for transform.  CPU generate wrong data
      // ScopeTimer timer("morton");
      std::transform(
          // dpl::execution::make_device_policy(q_ct1),
          beg,
          end,
          codes_beg,
          CalcMorton(octreeGlobal.minp, octreeGlobal.maxp));
    }

    int* indices_beg = indices.ptr();
    {
      // ScopeTimer timer("sort");
      q_ct1
          .parallel_for(sycl::range<1>(indices.size()),
                        [=](sycl::id<1> index) {
                          indices_beg[index] = static_cast<int>(index[0]);
                        })
          .wait();
      dpl::sort_by_key(
          dpl::execution::make_device_policy(q_ct1), codes_beg, codes_end, indices_beg);
    }

    {
      ////ScopeTimer timer("perm");
      // thrust::copy(make_permutation_iterator(beg, indices_beg),
      //                   make_permutation_iterator(end, indices_end),
      //                   device_ptr<float3>(points_sorted.ptr()));
    }

    {
      float* xs = points_sorted.ptr(0);
      float* ys = points_sorted.ptr(1);
      float* zs = points_sorted.ptr(2);

      auto permutation_first = dpl::make_permutation_iterator(beg, indices_beg);
      auto permutation_last =
          permutation_first + points_num; // oneapi::dpl::make_permutation_iterator(end,
                                          // indices_end); ScopeTimer timer("perm2");
      std::transform(
          // dpl::execution::make_device_policy(q_ct1),
          permutation_first,
          permutation_last,
          dpl::make_zip_iterator(xs, ys, zs),
          PointType_to_tuple<PointType>());
    }
  }

  SingleStepBuild ssb;
  ssb.octree = octreeGlobal;
  ssb.codes = codes;
  ssb.points_number = (int)codes.size();
  // printFuncAttrib(singleStepKernel);

  q_ct1
      .submit([&](sycl::handler& cgh) {
        sycl::local_accessor<int, 0> nodes_num_acc_ct1(cgh);
        sycl::local_accessor<int, 0> tasks_beg_acc_ct1(cgh);
        sycl::local_accessor<int, 0> tasks_end_acc_ct1(cgh);
        sycl::local_accessor<int, 0> total_new_acc_ct1(cgh);
        sycl::local_accessor<volatile int> offsets_acc_ct1(sycl::range<1>(CTA_SIZE),
                                                           cgh);

        cgh.parallel_for(
            sycl::nd_range(sycl::range<1>(GRID_SIZE * CTA_SIZE),
                           sycl::range<1>(CTA_SIZE)),
            // subgroup size has to be 32 to match original CUDA implementation.
            [=](sycl::nd_item<1> item_ct1) [[sycl::reqd_sub_group_size(32)]] {
              sycl::local_ptr<int> nodes_num_ptr = nodes_num_acc_ct1;
              sycl::local_ptr<int> tasks_beg_ptr = tasks_beg_acc_ct1;
              sycl::local_ptr<int> tasks_end_ptr = tasks_end_acc_ct1;
              sycl::local_ptr<int> total_new_ptr = total_new_acc_ct1;
              sycl::local_ptr<volatile int> offsets_ptr = offsets_acc_ct1;
              pcl::oneapi::device::singleStepKernel(ssb,
                                                    item_ct1,
                                                    nodes_num_ptr,
                                                    tasks_beg_ptr,
                                                    tasks_end_ptr,
                                                    total_new_ptr,
                                                    offsets_ptr);
            });
      })
      .wait();
}
