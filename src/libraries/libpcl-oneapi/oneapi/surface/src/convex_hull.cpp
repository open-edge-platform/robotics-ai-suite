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
 *  COPYRIGHT OWNER OR CONTR
 IBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include <pcl/oneapi/surface/convex_hull.h>
#include <pcl/oneapi/utils/device/static_check.hpp>
#include <pcl/exceptions.h>

#include "internal.h"

pcl::oneapi::device::FacetStream::FacetStream(std::size_t buffer_size,
                                              sycl::queue& queue)
: queue_(&queue)
{
  verts_inds.create(3, buffer_size, queue_);
  head_points.create(buffer_size, queue_);

  scan_buffer.create(buffer_size, queue_);
  facet_count = 0;

  verts_inds2.create(3, buffer_size, queue_);
  head_points2.create(buffer_size, queue_);

  empty_facets.create(3, buffer_size, queue_);

  int zero = 0;
  empty_count.upload(&zero, 1);
}

bool
pcl::oneapi::device::FacetStream::canSplit() const
{
  return (bool)(static_cast<Eigen::Index>(facet_count * 3) < verts_inds.cols());
}

struct pcl::oneapi::PseudoConvexHull3D::Impl {
  Impl(std::size_t buffer_size) : buffer_size(buffer_size) {}
  ~Impl() {};

  std::size_t buffer_size;
};

pcl::oneapi::PseudoConvexHull3D::PseudoConvexHull3D(std::size_t bsize)
: queue_(&pcl::oneapi::getDefaultQueue())
{
  impl_.reset(new Impl(bsize));
}
pcl::oneapi::PseudoConvexHull3D::~PseudoConvexHull3D() {}

void
pcl::oneapi::PseudoConvexHull3D::setQueue(sycl::queue& queue)
{
  queue_ = &queue;
}

sycl::queue&
pcl::oneapi::PseudoConvexHull3D::getQueue() const
{
  return *queue_;
}

void
pcl::oneapi::PseudoConvexHull3D::reconstruct(const Cloud& cloud,
                                             DeviceArray2D<int>& vertexes)
{
  if (cloud.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The pseudo-convex-hull cloud and queue must share a SYCL context");

  const device::Cloud& c = (const device::Cloud&)cloud;

  device::FacetStream fs(impl_->buffer_size, getQueue());
  device::PointStream ps(c, getQueue());

  ps.computeInitalSimplex();

  fs.setInitialFacets(ps.simplex);
  ps.initalClassify();

  for (;;) {
    // new external points number
    ps.cloud_size = ps.searchFacetHeads(fs.facet_count, fs.head_points);
    if (ps.cloud_size == 0)
      break;

    fs.compactFacets();
    ps.classify(fs);

    if (!fs.canSplit())
      throw PCLException(
          "Can't split facets, please enlarge default buffer", __FILE__, "", __LINE__);

    fs.splitFacets();
  }

  int ecount;
  int fcount = fs.facet_count;
  fs.empty_count.download(&ecount);

  vertexes.create(3, fcount + ecount, &getQueue());
  DeviceArray2D<int> subf(3, fcount, vertexes.ptr(), vertexes.step());
  DeviceArray2D<int> sube(3, ecount, vertexes.ptr() + fcount, vertexes.step());

  DeviceArray2D<int>(3, fcount, fs.verts_inds.ptr(), fs.verts_inds.step()).copyTo(subf);
  DeviceArray2D<int>(3, ecount, fs.empty_facets.ptr(), fs.empty_facets.step())
      .copyTo(sube);
}

void
pcl::oneapi::PseudoConvexHull3D::reconstruct(const Cloud& points, Cloud& output)
{
  DeviceArray2D<int> vertexes;
  reconstruct(points, vertexes);

  DeviceArray<int> cont(vertexes.cols() * vertexes.rows(), &getQueue());
  DeviceArray2D<int> buf(3, vertexes.cols(), cont.ptr(), vertexes.cols() * sizeof(int));
  vertexes.copyTo(buf);

  std::size_t new_size = device::remove_duplicates(getQueue(), cont);
  DeviceArray<int> new_cont(cont.ptr(), new_size);
  output.create(new_size, &getQueue());

  const device::Cloud& c = (const device::Cloud&)points;
  device::Cloud& o = (device::Cloud&)output;

  device::pack_hull(getQueue(), c, new_cont, o);
}
