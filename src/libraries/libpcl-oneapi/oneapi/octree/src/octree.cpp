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

#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/oneapi/utils/device/static_check.hpp>
#include <pcl/oneapi/utils/safe_call.hpp>
#include <pcl/exceptions.h>

#include "internal.hpp"
#include <sycl/sycl.hpp>

#include <cassert>

using namespace pcl::oneapi::device;

//////////////////////////////////////////////////////////////////////////////////////
//////////////// Octree Host Interface implementation ////////////////////////////////

pcl::oneapi::Octree::Octree() : cloud_(nullptr), impl(nullptr)
{
  Static<sizeof(PointType) == sizeof(OctreeImpl::PointType)>::check();

  impl = new OctreeImpl();
  built_ = false;
}

pcl::oneapi::Octree::Octree(const pcl::oneapi::Octree& src)
: cloud_(nullptr), impl(nullptr)
{
  Static<sizeof(PointType) == sizeof(OctreeImpl::PointType)>::check();

  impl = new OctreeImpl();
  built_ = false;

  memcpy(impl, src.impl, sizeof(OctreeImpl));
}

pcl::oneapi::Octree::~Octree() { clear(); }

void
pcl::oneapi::Octree::clear()
{
  delete static_cast<OctreeImpl*>(impl);
}

pcl::oneapi::Octree&
pcl::oneapi::Octree::operator=(const pcl::oneapi::Octree& src)
{
  if (&src == this) {
    return *this;
  }
  memcpy(impl, src.impl, sizeof(OctreeImpl));
  return *this;
}

void
pcl::oneapi::Octree::setCloud(const PointCloud& cloud_arg)
{
  if (cloud_arg.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument("The octree cloud and queue must share a SYCL context");

  const OctreeImpl::PointCloud& cloud = (const OctreeImpl::PointCloud&)cloud_arg;
  cloud_ = &cloud_arg;
  static_cast<OctreeImpl*>(impl)->setCloud(cloud);
}

void
pcl::oneapi::Octree::setQueue(sycl::queue& queue)
{
  if (cloud_ && cloud_->getQueue().get_context() != queue.get_context())
    throw std::invalid_argument("The octree cloud and queue must share a SYCL context");
  static_cast<OctreeImpl*>(impl)->setQueue(queue);
}

sycl::queue&
pcl::oneapi::Octree::getQueue() const
{
  return static_cast<OctreeImpl*>(impl)->getQueue();
}

void
pcl::oneapi::Octree::build()
{
  static_cast<OctreeImpl*>(impl)->build();
  built_ = true;
}

bool
pcl::oneapi::Octree::isBuilt() const
{
  return built_;
}

void
pcl::oneapi::Octree::internalDownload()
{
  static_cast<OctreeImpl*>(impl)->internalDownload();
}

void
pcl::oneapi::Octree::radiusSearchHost(const PointType& center,
                                      float radius,
                                      std::vector<int>& out,
                                      int max_nn)
{
  if (!static_cast<OctreeImpl*>(impl)->host_octree.downloaded)
    internalDownload();

  OctreeImpl::PointType query;
  query.x() = center.x;
  query.y() = center.y;
  query.z() = center.z;

  static_cast<OctreeImpl*>(impl)->radiusSearchHost(query, radius, out, max_nn);
}

void
pcl::oneapi::Octree::approxNearestSearchHost(const PointType& query,
                                             int& out_index,
                                             float& sqr_dist)
{
  if (!static_cast<OctreeImpl*>(impl)->host_octree.downloaded)
    internalDownload();

  OctreeImpl::PointType q;
  q.x() = query.x;
  q.y() = query.y;
  q.z() = query.z;

  static_cast<OctreeImpl*>(impl)->approxNearestSearchHost(q, out_index, sqr_dist);
}

void
pcl::oneapi::Octree::radiusSearch(const Queries& queries,
                                  float radius,
                                  int max_results,
                                  NeighborIndices& results) const
{
  assert(queries.size() > 0);
  if (queries.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The octree queries and queue must share a SYCL context");
  results.data.create(queries.size() * max_results, &getQueue());
  results.max_elems = max_results;
  results.sizes.create(queries.size(), &getQueue());

  const OctreeImpl::Queries& q = (const OctreeImpl::Queries&)queries;
  static_cast<OctreeImpl*>(impl)->radiusSearch(q, radius, results);
}

void
pcl::oneapi::Octree::radiusSearch(const Queries& queries,
                                  const Radiuses& radiuses,
                                  int max_results,
                                  NeighborIndices& results) const
{
  assert(queries.size() > 0);
  assert(queries.size() == radiuses.size());
  if (queries.getQueue().get_context() != getQueue().get_context() ||
      radiuses.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The octree inputs and queue must share a SYCL context");
  results.data.create(queries.size() * max_results, &getQueue());
  results.max_elems = max_results;
  results.sizes.create(queries.size(), &getQueue());

  const OctreeImpl::Queries& q = (const OctreeImpl::Queries&)queries;
  static_cast<OctreeImpl*>(impl)->radiusSearch(q, radiuses, results);
}

void
pcl::oneapi::Octree::radiusSearch(const Queries& queries,
                                  const Indices& indices,
                                  float radius,
                                  int max_results,
                                  NeighborIndices& results) const
{
  assert(queries.size() > 0 && indices.size() > 0);
  if (queries.getQueue().get_context() != getQueue().get_context() ||
      indices.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The octree inputs and queue must share a SYCL context");
  results.data.create(indices.size() * max_results, &getQueue());
  results.max_elems = max_results;
  results.sizes.create(indices.size(), &getQueue());

  const OctreeImpl::Queries& q = (const OctreeImpl::Queries&)queries;
  static_cast<OctreeImpl*>(impl)->radiusSearch(q, indices, radius, results);
}

void
pcl::oneapi::Octree::approxNearestSearch(const Queries& queries,
                                         NeighborIndices& results,
                                         ResultSqrDists& sqr_distance) const
{
  assert(queries.size() > 0);
  if (queries.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The octree queries and queue must share a SYCL context");
  results.data.create(queries.size(), &getQueue());
  results.max_elems = 1;
  sqr_distance.create(queries.size(), &getQueue());

  const OctreeImpl::Queries& q = (const OctreeImpl::Queries&)queries;
  static_cast<OctreeImpl*>(impl)->approxNearestSearch(q, results, sqr_distance);
}

void
pcl::oneapi::Octree::nearestKSearchBatch(const Queries& queries,
                                         int k,
                                         NeighborIndices& results) const
{
  ResultSqrDists sqr_distances;
  nearestKSearchBatch(queries, k, results, sqr_distances);
}

void
pcl::oneapi::Octree::nearestKSearchBatch(const Queries& queries,
                                         int k,
                                         NeighborIndices& results,
                                         ResultSqrDists& sqr_distances) const
{
  assert(queries.size() > 0);
  if (queries.getQueue().get_context() != getQueue().get_context())
    throw std::invalid_argument(
        "The octree queries and queue must share a SYCL context");
  results.data.create(queries.size() * k, &getQueue());
  results.max_elems = k;
  results.sizes.create(queries.size(), &getQueue());
  sqr_distances.create(queries.size() * k, &getQueue());

  const OctreeImpl::Queries& q = (const OctreeImpl::Queries&)queries;

  static_cast<OctreeImpl*>(impl)->nearestKSearchBatch(q, k, results, sqr_distances);
}

//////////////////////////////////////////////////////////////////////////////////////
//////////////// Brute Force Radius Search Mediator //////////////////////////////////

// void pcl::oneapi::bruteForceRadiusSearchGPU(const Octree::PointCloud& cloud, const
// PointXYZ& query,  float radius,  DeviceArray<int>& result,  DeviceArray<int>& buffer)
// {
// using PointType = OctreeImpl::PointType;
// using PointCloud = OctreeImpl::PointCloud;

// PointType query_local;
// query_local.x() = query.x;
// query_local.y() = query.y;
// query_local.z() = query.z;

// Static<sizeof(PointType) == sizeof(OctreeImpl::PointType)>::check();

// PointCloud cloud_local((PointType*)cloud.ptr(), cloud.size());
// bruteForceRadiusSearch(cloud_local, query_local, radius, result, buffer);
// }
