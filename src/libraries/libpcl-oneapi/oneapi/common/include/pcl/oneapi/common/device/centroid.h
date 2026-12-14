/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010, Willow Garage, Inc.
 *  Copyright (c) 2012-, Open Perception, Inc.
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
 */

#pragma once

#include <pcl/oneapi/common/device/matrix_types.h>

#ifndef __device_inline__
#define __device_inline__ __inline__ __attribute__((always_inline))
#endif

namespace pcl {
namespace oneapi {
namespace device {
template <typename PointT>
__device_inline__ void
compute3DCentroid(const PointT* cloud,
                  const int* indices,
                  const int start,
                  const int end,
                  sycl::float3& centroid_out)
{
  const int neighbour = end - start;

  if (neighbour == 0)
    centroid_out = sycl::float3(
        cloud[indices[start]].x, cloud[indices[start]].y, cloud[indices[start]].z);

  sycl::float3 centroid = sycl::float3(0.0f);
  for (int i = start; i < end; i++) {
    centroid +=
        sycl::float3(cloud[indices[i]].x, cloud[indices[i]].y, cloud[indices[i]].z);
  }

  centroid /= neighbour;

  centroid_out = centroid;
}

template <typename PointT>
__device_inline__ void
computeCovarianceMatrix(const PointT* cloud,
                        const int* indices,
                        const int start,
                        const int end,
                        const sycl::float3& centroid,
                        matrix3x3f& covariance)
{
  covariance.setZero();

  for (int i = start; i < end; i++) {
    sycl::float3 pt;
    sycl::float3 cloud_pt =
        sycl::float3(cloud[indices[i]].x, cloud[indices[i]].y, cloud[indices[i]].z);
    pt = cloud_pt - centroid;

    covariance[1].y() += pt.y() * pt.y();
    covariance[1].z() += pt.y() * pt.z();
    covariance[2].z() += pt.z() * pt.z();

    pt *= pt.x();
    covariance[0] += pt;
  }

  covariance[1].x() = covariance[0].y();
  covariance[2].x() = covariance[0].z();
  covariance[2].y() = covariance[1].z();
}

} // namespace device
} // namespace oneapi
} // namespace pcl
