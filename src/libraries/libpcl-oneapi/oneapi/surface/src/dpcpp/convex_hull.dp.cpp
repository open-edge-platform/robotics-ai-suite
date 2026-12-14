/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2011, Willow Garage, Inc.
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
 */

#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/utils/common.h>
#include <pcl/oneapi/utils/device/algorithm.hpp>
#include <pcl/oneapi/utils/device/static_check.hpp>
#include <pcl/oneapi/utils/device/warp.hpp>

#include "device.h"
#include "internal.h"
#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <oneapi/dpl/numeric>
#include <sycl/sycl.hpp>

#include <limits>
#include <numeric>

namespace pcl {
namespace oneapi {
namespace device {
template <bool use_max>
struct IndOp {
  inline std::tuple<float, int>
  operator()(const std::tuple<float, int>& e1, const std::tuple<float, int>& e2) const
  {
    std::tuple<float, int> res;

    if (use_max)
      std::get<0>(res) = sycl::fmax((float)(std::get<0>(e1)), (float)(std::get<0>(e2)));
    else
      std::get<0>(res) = sycl::fmin((float)(std::get<0>(e1)), (float)(std::get<0>(e2)));

    std::get<1>(res) =
        (std::get<0>(res) == std::get<0>(e1)) ? std::get<1>(e1) : std::get<1>(e2);
    return res;
  }
};

struct X {
  inline std::tuple<float, int>
  operator()(const std::tuple<PointType, int>& in) const
  {
    return std::tuple<float, int>(std::get<0>(in).x(), std::get<1>(in));
  }
};

struct Y {
  inline float
  operator()(const PointType& in) const
  {
    return in.y();
  }
};

struct Z {
  inline float
  operator()(const PointType& in) const
  {
    return in.z();
  }
};

struct LineDist {
  sycl::float3 x1, x2;
  LineDist(const PointType& p1, const PointType& p2) : x1(tr(p1)), x2(tr(p2)) {}

  inline std::tuple<float, int>
  operator()(const std::tuple<PointType, int>& in) const
  {
    sycl::float3 x0 = tr(std::get<0>(in));

    float dist = norm(cross(x0 - x1, x0 - x2)) / norm(x1 - x2);

    return std::tuple<float, int>(dist, std::get<1>(in));
  }
};

struct PlaneDist {
  sycl::float3 x1, n;
  PlaneDist(const PointType& p1, const PointType& p2, const PointType& p3) : x1(tr(p1))
  {
    sycl::float3 x2 = tr(p2), x3 = tr(p3);
    n = normalized(cross(x2 - x1, x3 - x1));
  }

  inline std::tuple<float, int>
  operator()(const std::tuple<PointType, int>& in) const
  {
    sycl::float3 x0 = tr(std::get<0>(in));
    float dist = sycl::fabs(dot(n, x0 - x1));
    return std::tuple<float, int>(dist, std::get<1>(in));
  }
};

template <typename It, typename Unary, typename Init, typename Binary>
int
transform_reduce_index(
    sycl::queue& queue, It beg, It end, Unary unop, Init init, Binary binary)
{
  ::oneapi::dpl::counting_iterator<int> cbeg(0);
  ::oneapi::dpl::counting_iterator<int> cend = cbeg + std::distance(beg, end);

  std::tuple<float, int> t =
      std::transform_reduce(::oneapi::dpl::execution::make_device_policy(queue),
                            ::oneapi::dpl::make_zip_iterator(beg, cbeg),
                            ::oneapi::dpl::make_zip_iterator(end, cend),
                            init,
                            binary,
                            unop);

  return std::get<1>(t);
}

template <typename It, typename Unary>
int
transform_reduce_min_index(sycl::queue& queue, It beg, It end, Unary unop)
{
  std::tuple<float, int> min_tuple(std::numeric_limits<float>::max(), 0);
  return transform_reduce_index(queue, beg, end, unop, min_tuple, IndOp<false>());
}

template <typename It, typename Unary>
int
transform_reduce_max_index(sycl::queue& queue, It beg, It end, Unary unop)
{
  std::tuple<float, int> max_tuple(std::numeric_limits<float>::min(), 0);
  return transform_reduce_index(queue, beg, end, unop, max_tuple, IndOp<true>());
}
} // namespace device
} // namespace oneapi
} // namespace pcl

pcl::oneapi::device::PointStream::PointStream(const Cloud& cloud_, sycl::queue& queue)
: cloud(cloud_), queue_(&queue)
{
  cloud_size = cloud.size();
  facets_dists.create(cloud_size, queue_);
  perm.create(cloud_size, queue_);

  int* permutation = perm.ptr();
  queue_->parallel_for(sycl::range<1>(cloud_size), [=](sycl::id<1> index) {
    permutation[index] = static_cast<int>(index[0]);
  });
}

void
pcl::oneapi::device::PointStream::computeInitalSimplex()
{
  const PointType* beg = cloud.ptr();
  const PointType* end = beg + cloud_size;

  int minx = transform_reduce_min_index(*queue_, beg, end, X());
  int maxx = transform_reduce_max_index(*queue_, beg, end, X());

  PointType p1 = *(beg + minx);
  PointType p2 = *(beg + maxx);

  int maxl = transform_reduce_max_index(*queue_, beg, end, LineDist(p1, p2));

  PointType p3 = *(beg + maxl);

  int maxp = transform_reduce_max_index(*queue_, beg, end, PlaneDist(p1, p2, p3));

  PointType p4 = *(beg + maxp);

  simplex.x1 = tr(p1);
  simplex.x2 = tr(p2);
  simplex.x3 = tr(p3);
  simplex.x4 = tr(p4);

  simplex.i1 = minx;
  simplex.i2 = maxx;
  simplex.i3 = maxl;
  simplex.i4 = maxp;

  float maxy =
      std::transform_reduce(::oneapi::dpl::execution::make_device_policy(*queue_),
                            beg,
                            end,
                            std::numeric_limits<float>::min(),
                            sycl::maximum<float>(),
                            Y());
  float miny =
      std::transform_reduce(::oneapi::dpl::execution::make_device_policy(*queue_),
                            beg,
                            end,
                            std::numeric_limits<float>::max(),
                            sycl::minimum<float>(),
                            Y());

  float maxz =
      std::transform_reduce(::oneapi::dpl::execution::make_device_policy(*queue_),
                            beg,
                            end,
                            std::numeric_limits<float>::min(),
                            sycl::maximum<float>(),
                            Z());
  float minz =
      std::transform_reduce(::oneapi::dpl::execution::make_device_policy(*queue_),
                            beg,
                            end,
                            std::numeric_limits<float>::max(),
                            sycl::minimum<float>(),
                            Z());

  float dx = (p2.x() - p1.x());
  float dy = (maxy - miny);
  float dz = (maxz - minz);

  cloud_diag = sqrt(dx * dx + dy * dy + dz * dz);

  simplex.p1 = compute_plane(simplex.x4, simplex.x2, simplex.x3, simplex.x1);
  simplex.p2 = compute_plane(simplex.x3, simplex.x1, simplex.x4, simplex.x2);
  simplex.p3 = compute_plane(simplex.x2, simplex.x1, simplex.x4, simplex.x3);
  simplex.p4 = compute_plane(simplex.x1, simplex.x2, simplex.x3, simplex.x4);
}

namespace pcl {
namespace oneapi {
namespace device {
void
init_fs(int i1, int i2, int i3, int i4, PtrStep<int> verts_inds)
{
  *(sycl::int4*)verts_inds.ptr(0) = sycl::int4(i2, i1, i1, i1);
  *(sycl::int4*)verts_inds.ptr(1) = sycl::int4(i3, i3, i2, i2);
  *(sycl::int4*)verts_inds.ptr(2) = sycl::int4(i4, i4, i4, i3);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::FacetStream::setInitialFacets(const InitalSimplex& s)
{
  queue_
      ->submit([&](sycl::handler& cgh) {
        PtrStep<int> verts_inds_ct4 = verts_inds;

        cgh.parallel_for(
            sycl::nd_range<3>(sycl::range<3>(1, 1, 1), sycl::range<3>(1, 1, 1)),
            [=](sycl::nd_item<3> item_ct1) {
              pcl::oneapi::device::init_fs(s.i1, s.i2, s.i3, s.i4, verts_inds_ct4);
            });
      })
      .wait();

  facet_count = 4;
}

///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////

namespace pcl {
namespace oneapi {
namespace device {
struct InitalClassify {
  float diag;
  sycl::float4 pl1, pl2, pl3, pl4;

  InitalClassify(const sycl::float4& p1,
                 const sycl::float4& p2,
                 const sycl::float4& p3,
                 const sycl::float4& p4,
                 float diagonal)
  : diag(diagonal), pl1(p1), pl2(p2), pl3(p3), pl4(p4)
  {
    pl1 = normalize_plane(pl1);
    pl2 = normalize_plane(pl2);
    pl3 = normalize_plane(pl3);
    pl4 = normalize_plane(pl4);
  }

  inline std::uint64_t
  operator()(const PointType& p) const
  {
    sycl::float4 x = p;
    x.w() = 1;

    float d0 = dot(pl1, x);
    float d1 = dot(pl2, x);
    float d2 = dot(pl3, x);
    float d3 = dot(pl4, x);

    float dists[] = {d0, d1, d2, d3};
    int negs_inds[4];
    int neg_count = 0;

    int idx = std::numeric_limits<int>::max();
    float dist = 0;

#pragma unroll
    for (int i = 0; i < 4; ++i)
      if (dists[i] < 0)
        negs_inds[neg_count++] = i;

    if (neg_count == 3) {
      int i1 = negs_inds[1];
      int i2 = negs_inds[2];

      int ir = sycl::fabs(dists[i1]) < sycl::fabs(dists[i2]) ? i2 : i1;
      negs_inds[1] = ir;
      --neg_count;
    }

    if (neg_count == 2) {
      int i1 = negs_inds[0];
      int i2 = negs_inds[1];

      int ir = sycl::fabs(dists[i1]) < sycl::fabs(dists[i2]) ? i2 : i1;
      negs_inds[0] = ir;
      --neg_count;
    }

    if (neg_count == 1) {
      idx = negs_inds[0];
      dist = diag - sycl::fabs(dists[idx]); // to ensure that sorting order is
                                            // inverse, i.e. distant points go first
    }

    // if (neg_count == 0)
    //   then internal point ==>> idx = std::numeric_limits<int>::max()

    std::uint64_t res = idx;
    res <<= 32;
    return res + *reinterpret_cast<unsigned int*>(&dist);
  }
};

void
initalClassifyKernel(const InitalClassify ic,
                     const PointType* points,
                     int cloud_size,
                     std::uint64_t* output,
                     sycl::nd_item<3>& item_ct1)
{
  int index = item_ct1.get_local_id(2) +
              item_ct1.get_group(2) * item_ct1.get_local_range().get(2);

  if (index < cloud_size)
    output[index] = ic(points[index]);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::PointStream::initalClassify()
{
  std::uint64_t* out = facets_dists.ptr();

  InitalClassify ic(simplex.p1, simplex.p2, simplex.p3, simplex.p4, cloud_diag);
  queue_
      ->submit([&](sycl::handler& cgh) {
        const PointType* cloud_ct1 = cloud;
        int cloud_size_ct2 = cloud_size;
        std::uint64_t* facets_dists_ct3 = facets_dists;

        cgh.parallel_for(
            sycl::nd_range<3>(sycl::range<3>(1, 1, divUp(cloud_size, 256)) *
                                  sycl::range<3>(1, 1, 256),
                              sycl::range<3>(1, 1, 256)),
            [=](sycl::nd_item<3> item_ct1) {
              pcl::oneapi::device::initalClassifyKernel(
                  ic, cloud_ct1, cloud_size_ct2, facets_dists_ct3, item_ct1);
            });
      })
      .wait();

  ::oneapi::dpl::sort_by_key(::oneapi::dpl::execution::make_device_policy(*queue_),
                             out,
                             out + cloud_size,
                             perm.ptr());
}

///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////

namespace pcl {
namespace oneapi {
namespace device {
struct SearchFacetHeads {
  std::uint64_t* facets_dists;
  int cloud_size;
  int facet_count;
  int* perm;
  const PointType* points;

  mutable int* head_points;
  // bool logger;

  inline void
  operator()(int facet, int* new_cloud_size) const
  {
    const std::uint64_t* b = facets_dists;
    const std::uint64_t* e = b + cloud_size;

    bool last_thread = facet == facet_count;

    int search_value = !last_thread ? facet : std::numeric_limits<int>::max();
    int index = lower_bound(b, e, search_value, LessThanByFacet()) - b;

    if (last_thread)
      *new_cloud_size = index;
    else {
      bool not_found = index == cloud_size || (facet != (facets_dists[index] >> 32));

      head_points[facet] = not_found ? -1 : perm[index];
    }
  }
};

void
searchFacetHeadsKernel(const SearchFacetHeads sfh,
                       sycl::nd_item<3>& item_ct1,
                       int* new_cloud_size)
{
  int facet = item_ct1.get_local_id(2) +
              item_ct1.get_local_range().get(2) * item_ct1.get_group(2);

  if (facet <= sfh.facet_count)
    sfh(facet, new_cloud_size);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

int
pcl::oneapi::device::PointStream::searchFacetHeads(std::size_t facet_count,
                                                   DeviceArray<int>& head_points)
{
  SearchFacetHeads sfh;

  sfh.facets_dists = facets_dists;
  sfh.cloud_size = (int)cloud_size;
  sfh.facet_count = (int)facet_count;
  sfh.perm = perm;
  sfh.points = cloud.ptr();
  sfh.head_points = head_points;

  DeviceArray<int> new_cloud_size(1, queue_);
  const int initial_cloud_size = 0;
  new_cloud_size.upload(&initial_cloud_size, 1);

  queue_
      ->submit([&](sycl::handler& cgh) {
        int* new_cloud_size_ptr_ct1 = new_cloud_size.ptr();

        cgh.parallel_for(
            sycl::nd_range<3>(sycl::range<3>(1, 1, divUp(facet_count + 1, 256)) *
                                  sycl::range<3>(1, 1, 256),
                              sycl::range<3>(1, 1, 256)),
            [=](sycl::nd_item<3> item_ct1) {
              pcl::oneapi::device::searchFacetHeadsKernel(
                  sfh, item_ct1, new_cloud_size_ptr_ct1);
            });
      })
      .wait();

  int new_size;
  queue_->memcpy(&new_size, new_cloud_size.ptr(), sizeof(new_size)).wait();

  return new_size;
}

///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////

namespace pcl {
namespace oneapi {
namespace device {
struct NotMinus1 {
  inline int
  operator()(const int& v) const
  {
    return (v == -1) ? 0 : 1;
  }
};

struct Compaction {
  enum {
    CTA_SIZE = 256,

    WARPS = CTA_SIZE / Warp::WARP_SIZE
  };

  int* head_points_in;
  PtrStep<int> verts_inds_in;

  int* scan_buffer;
  int facet_count;

  mutable int* head_points_out;
  mutable PtrStep<int> verts_inds_out;

  mutable PtrStep<int> empty_facets;
  mutable int* empty_count;

  inline void
  operator()(sycl::nd_item<3>& item_ct1, volatile int* wapr_buffer) const
  {
    int idx = item_ct1.get_local_id(2) +
              item_ct1.get_group(2) * item_ct1.get_local_range().get(2);

#if 0x7FFFFFFF >= 9000
    if (sycl::all_of_group(
            item_ct1.get_sub_group(),
            //(~__activemask() &
            (~0xffffffff & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) ||
                idx >= facet_count))
      return;
#else
    if (sycl::all_of_group(item_ct1.get_sub_group(), idx >= facet_count))
      return;
#endif

    int empty = 0;

    if (idx < facet_count) {
      int head_idx = head_points_in[idx];
      if (head_idx != -1) {
        int offset = scan_buffer[idx];

        head_points_out[offset] = head_idx;

        verts_inds_out.ptr(0)[offset] = verts_inds_in.ptr(0)[idx];
        verts_inds_out.ptr(1)[offset] = verts_inds_in.ptr(1)[idx];
        verts_inds_out.ptr(2)[offset] = verts_inds_in.ptr(2)[idx];
      }
      else
        empty = 1;
    }

#if 0x7FFFFFFF >= 9000
    int total = sycl::popcount(sycl::reduce_over_group(
        item_ct1.get_sub_group(),
        //(__activemask() & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
        (0xffffffff & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) && empty
            ? (0x1 << item_ct1.get_sub_group().get_local_linear_id())
            : 0,
        sycl::plus<>()));
#else
    int total = sycl::popcount(sycl::reduce_over_group(
        item_ct1.get_sub_group(),
        empty ? (0x1 << item_ct1.get_sub_group().get_local_linear_id()) : 0,
        sycl::plus<>()));
#endif
    if (total > 0) {
#if 0x7FFFFFFF >= 9000
      int offset = Warp::binaryExclScan(
          sycl::reduce_over_group(
              item_ct1.get_sub_group(),
              //(__activemask() &
              (0xffffffff & (0x1 << item_ct1.get_sub_group().get_local_linear_id())) &&
                      empty
                  ? (0x1 << item_ct1.get_sub_group().get_local_linear_id())
                  : 0,
              sycl::plus<>()),
          item_ct1);
#else
      int offset = Warp::binaryExclScan(
          sycl::reduce_over_group(
              item_ct1.get_sub_group(),
              empty ? (0x1 << item_ct1.get_sub_group().get_local_linear_id()) : 0,
              sycl::plus<>()),
          item_ct1);
#endif

      int laneid = Warp::laneId(item_ct1);
      int warpid = Warp::id(item_ct1);
      if (laneid == 0) {
        sycl::atomic_ref<int,
                         sycl::memory_order::relaxed,
                         sycl::memory_scope::device,
                         sycl::access::address_space::global_space>
            counter(*empty_count);
        int old = counter.fetch_add(total);
        wapr_buffer[warpid] = old;
      }
      int old = wapr_buffer[warpid];

      if (empty) {
        empty_facets.ptr(0)[old + offset] = verts_inds_in.ptr(0)[idx];
        empty_facets.ptr(1)[old + offset] = verts_inds_in.ptr(1)[idx];
        empty_facets.ptr(2)[old + offset] = verts_inds_in.ptr(2)[idx];
      }
    }
  }
};

void
compactionKernel(const Compaction c,
                 sycl::nd_item<3>& item_ct1,
                 volatile int* wapr_buffer)
{
  c(item_ct1, wapr_buffer);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::FacetStream::compactFacets()
{
  int old_empty_count;
  empty_count.download(&old_empty_count);

  int* begin = head_points.ptr();
  int* end = begin + facet_count;
  int* output = scan_buffer.ptr();

  std::transform_exclusive_scan(::oneapi::dpl::execution::make_device_policy(*queue_),
                                begin,
                                end,
                                output,
                                0,
                                std::plus<int>{},
                                NotMinus1());

  Compaction c;

  c.verts_inds_in = verts_inds;
  c.head_points_in = head_points;

  c.scan_buffer = scan_buffer;
  c.facet_count = facet_count;

  c.head_points_out = head_points2;
  c.verts_inds_out = verts_inds2;

  c.empty_facets = empty_facets;
  c.empty_count = empty_count;

  int block = Compaction::CTA_SIZE;
  int grid = divUp(facet_count, block);

  queue_
      ->submit([&](sycl::handler& cgh) {
        sycl::local_accessor<volatile int> wapr_buffer_acc_ct1(
            sycl::range<1>(8 /*WARPS*/), cgh);

        cgh.parallel_for(
            sycl::nd_range<3>(sycl::range<3>(1, 1, grid) * sycl::range<3>(1, 1, block),
                              sycl::range<3>(1, 1, block)),
            [=](sycl::nd_item<3> item_ct1) [[sycl::reqd_sub_group_size(32)]] {
              pcl::oneapi::device::compactionKernel(
                  c,
                  item_ct1,
                  wapr_buffer_acc_ct1.get_multi_ptr<sycl::access::decorated::no>()
                      .get());
            });
      })
      .wait();

  verts_inds.swap(verts_inds2);
  head_points.swap(head_points2);

  int new_empty_count;
  empty_count.download(&new_empty_count);

  facet_count -= new_empty_count - old_empty_count;
}

///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////

namespace pcl {
namespace oneapi {
namespace device {
struct Classify {
  std::uint64_t* facets_dists;
  int* scan_buffer;

  int* head_points;
  int* perm;
  PtrStep<int> verts_inds;

  const PointType* points;

  float diag;

  int facet_count;

  inline void
  operator()(int point_idx) const
  {
    int perm_index = perm[point_idx];

    int facet = facets_dists[point_idx] >> 32;
    facet = scan_buffer[facet];

    int hi = head_points[facet];

    if (hi == perm_index) {
      std::uint64_t res = std::numeric_limits<int>::max();
      res <<= 32;
      facets_dists[point_idx] = res;
    }
    else {
      int i1 = verts_inds.ptr(0)[facet];
      int i2 = verts_inds.ptr(1)[facet];
      int i3 = verts_inds.ptr(2)[facet];

      sycl::float3 hp = tr(points[hi]);
      sycl::float3 v1 = tr(points[i1]);
      sycl::float3 v2 = tr(points[i2]);
      sycl::float3 v3 = tr(points[i3]);

      sycl::float4 p0 = compute_plane(hp, v1, v2, /*opposite*/ v3); // j
      sycl::float4 p1 = compute_plane(hp, v2, v3, /*opposite*/ v1); // facet_count + j
      sycl::float4 p2 = compute_plane(hp, v3, v1, /*opposite*/ v2); // facet_count + j*2

      p0 *= compue_inv_normal_norm(p0);
      p1 *= compue_inv_normal_norm(p1);
      p2 *= compue_inv_normal_norm(p2);

      sycl::float4 p = points[perm_index];
      p.w() = 1;

      float d0 = dot(p, p0);
      float d1 = dot(p, p1);
      float d2 = dot(p, p2);

      float dists[] = {d0, d1, d2};
      int negs_inds[3];
      int neg_count = 0;

      int new_idx = std::numeric_limits<int>::max();
      float dist = 0;

      int indeces[] = {facet, facet + facet_count, facet + facet_count * 2};

#pragma unroll
      for (int i = 0; i < 3; ++i)
        if (dists[i] < 0)
          negs_inds[neg_count++] = i;

      if (neg_count == 3) {
        int i1 = negs_inds[1];
        int i2 = negs_inds[2];

        int ir = sycl::fabs(dists[i1]) < sycl::fabs(dists[i2]) ? i2 : i1;
        negs_inds[1] = ir;
        --neg_count;
      }

      if (neg_count == 2) {
        int i1 = negs_inds[0];
        int i2 = negs_inds[1];

        int ir = sycl::fabs(dists[i1]) < sycl::fabs(dists[i2]) ? i2 : i1;
        negs_inds[0] = ir;
        --neg_count;
      }

      if (neg_count == 1) {
        new_idx = negs_inds[0];
        dist =
            diag - sycl::fabs(dists[new_idx]); // to ensure that sorting order is
                                               // inverse, i.e. distant points go first
        new_idx = indeces[new_idx];
      }

      // if (neg_count == 0)
      // new_idx = std::numeric_limits<int>::max() ==>> internal point

      std::uint64_t res = new_idx;
      res <<= 32;
      res += *reinterpret_cast<unsigned int*>(&dist);

      facets_dists[point_idx] = res;
    } /* if (hi == perm_index) */
  }
};

void
classifyKernel(const Classify c, int cloud_size, sycl::nd_item<3>& item_ct1)
{
  int point_idx = item_ct1.get_local_id(2) +
                  item_ct1.get_group(2) * item_ct1.get_local_range().get(2);

  if (point_idx < cloud_size)
    c(point_idx);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::PointStream::classify(FacetStream& fs)
{
  Classify c;

  c.facets_dists = facets_dists;
  c.scan_buffer = fs.scan_buffer;
  c.head_points = fs.head_points;
  c.perm = perm;

  c.verts_inds = fs.verts_inds;
  c.points = cloud;

  c.diag = cloud_diag;
  c.facet_count = fs.facet_count;

  queue_->submit([&](sycl::handler& cgh) {
    auto cloud_size_ct1 = cloud_size;

    cgh.parallel_for(sycl::nd_range<3>(sycl::range<3>(1, 1, divUp(cloud_size, 256)) *
                                           sycl::range<3>(1, 1, 256),
                                       sycl::range<3>(1, 1, 256)),
                     [=](sycl::nd_item<3> item_ct1) {
                       pcl::oneapi::device::classifyKernel(c, cloud_size_ct1, item_ct1);
                     });
  });
  queue_->wait_and_throw();

  std::uint64_t* begin = facets_dists.ptr();
  std::uint64_t* end = begin + cloud_size;
  int* permutation = perm.ptr();
  ::oneapi::dpl::sort_by_key(
      ::oneapi::dpl::execution::make_device_policy(*queue_), begin, end, permutation);
}

namespace pcl {
namespace oneapi {
namespace device {
struct SplitFacets {
  int* head_points;
  int facet_count;

  mutable PtrStep<int> verts_inds;

  inline void
  operator()(int facet) const
  {
    int hi = head_points[facet];
    int i1 = verts_inds.ptr(0)[facet];
    int i2 = verts_inds.ptr(1)[facet];
    int i3 = verts_inds.ptr(2)[facet];

    make_facet(hi, i1, i2, facet);
    make_facet(hi, i2, i3, facet + facet_count);
    make_facet(hi, i3, i1, facet + facet_count * 2);
  }

  inline void
  make_facet(int i1, int i2, int i3, int out_idx) const
  {
    verts_inds.ptr(0)[out_idx] = i1;
    verts_inds.ptr(1)[out_idx] = i2;
    verts_inds.ptr(2)[out_idx] = i3;
  }
};

void
splitFacetsKernel(const SplitFacets sf, sycl::nd_item<3>& item_ct1)
{
  int facet = item_ct1.get_local_id(2) +
              item_ct1.get_group(2) * item_ct1.get_local_range().get(2);

  if (facet < sf.facet_count)
    sf(facet);
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::FacetStream::splitFacets()
{
  SplitFacets sf;
  sf.head_points = head_points;
  sf.verts_inds = verts_inds;
  sf.facet_count = facet_count;

  queue_->parallel_for(sycl::nd_range<3>(sycl::range<3>(1, 1, divUp(facet_count, 256)) *
                                             sycl::range<3>(1, 1, 256),
                                         sycl::range<3>(1, 1, 256)),
                       [=](sycl::nd_item<3> item_ct1) {
                         pcl::oneapi::device::splitFacetsKernel(sf, item_ct1);
                       });
  queue_->wait_and_throw();

  facet_count *= 3;
}

size_t
pcl::oneapi::device::remove_duplicates(sycl::queue& queue, DeviceArray<int>& indeces)
{
  int* begin = indeces.ptr();
  int* end = begin + indeces.size();

  ::oneapi::dpl::sort(::oneapi::dpl::execution::make_device_policy(queue), begin, end);
  return static_cast<std::size_t>(
      std::unique(::oneapi::dpl::execution::make_device_policy(queue), begin, end) -
      begin);
}

namespace pcl {
namespace oneapi {
namespace device {
void
gatherKernel(const PtrSz<int> indeces,
             const PointType* src,
             PointType* dst,
             sycl::nd_item<3>& item_ct1)
{
  int idx = item_ct1.get_group(2) * item_ct1.get_local_range().get(2) +
            item_ct1.get_local_id(2);

  if (idx < indeces.size)
    dst[idx] = src[indeces.data[idx]];
}
} // namespace device
} // namespace oneapi
} // namespace pcl

void
pcl::oneapi::device::pack_hull(sycl::queue& queue,
                               const DeviceArray<PointType>& points,
                               const DeviceArray<int>& indeces,
                               DeviceArray<PointType>& output)
{
  output.create(indeces.size(), &queue);

  queue.submit([&](sycl::handler& cgh) {
    const PtrSz<int> indeces_ct0 = indeces;
    const PointType* points_ct1 = points;
    pcl::oneapi::device::PointType* output_ct2 = output;

    cgh.parallel_for(
        sycl::nd_range<3>(sycl::range<3>(1, 1, divUp(indeces.size(), 256)) *
                              sycl::range<3>(1, 1, 256),
                          sycl::range<3>(1, 1, 256)),
        [=](sycl::nd_item<3> item_ct1) {
          pcl::oneapi::device::gatherKernel(
              indeces_ct0, points_ct1, output_ct2, item_ct1);
        });
  });
  queue.wait_and_throw();
}
