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

#include <pcl/common/point_tests.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/oneapi/types.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

namespace pcl {
namespace oneapi {
// inline unsigned int
template <typename PointT>
unsigned int
computeMeanAndCovarianceMatrix(const PointCloudDev<PointT>& cloud,
                               const IndicesDev& indices,
                               Eigen::Matrix<float, 3, 3>& covariance_matrix,
                               Eigen::Matrix<float, 4, 1>& centroid)
{
  // Shifted data/with estimate of mean. This gives very good accuracy and good
  // performance. create the buffer on the stack which is much faster than using
  // cloud[indices[i]] and centroid as a buffer
  Eigen::Matrix<float, 1, 9, Eigen::RowMajor> accu =
      Eigen::Matrix<float, 1, 9, Eigen::RowMajor>::Zero();
  Eigen::Matrix<float, 3, 1> K(0.0, 0.0, 0.0);

  for (const auto& index : indices)
    if (isFinite(cloud[index])) {
      K.x() = cloud[index].x;
      K.y() = cloud[index].y;
      K.z() = cloud[index].z;
      break;
    }
  std::size_t point_count;
  if (cloud.is_dense) {
    point_count = indices.size();
    for (const auto& index : indices) {
      float x = cloud[index].x - K.x(), y = cloud[index].y - K.y(),
            z = cloud[index].z - K.z();
      accu[0] += x * x;
      accu[1] += x * y;
      accu[2] += x * z;
      accu[3] += y * y;
      accu[4] += y * z;
      accu[5] += z * z;
      accu[6] += x;
      accu[7] += y;
      accu[8] += z;
    }
  }
  else {
    point_count = 0;
    for (const auto& index : indices) {
      if (!isFinite(cloud[index]))
        continue;

      ++point_count;
      float x = cloud[index].x - K.x(), y = cloud[index].y - K.y(),
            z = cloud[index].z - K.z();
      accu[0] += x * x;
      accu[1] += x * y;
      accu[2] += x * z;
      accu[3] += y * y;
      accu[4] += y * z;
      accu[5] += z * z;
      accu[6] += x;
      accu[7] += y;
      accu[8] += z;
    }
  }

  if (point_count != 0) {
    accu /= static_cast<float>(point_count);
    centroid[0] = accu[6] + K.x();
    centroid[1] = accu[7] + K.y();
    centroid[2] = accu[8] + K.z();
    centroid[3] = 1;
    covariance_matrix.coeffRef(0) = accu[0] - accu[6] * accu[6];
    covariance_matrix.coeffRef(1) = accu[1] - accu[6] * accu[7];
    covariance_matrix.coeffRef(2) = accu[2] - accu[6] * accu[8];
    covariance_matrix.coeffRef(4) = accu[3] - accu[7] * accu[7];
    covariance_matrix.coeffRef(5) = accu[4] - accu[7] * accu[8];
    covariance_matrix.coeffRef(8) = accu[5] - accu[8] * accu[8];
    covariance_matrix.coeffRef(3) = covariance_matrix.coeff(1);
    covariance_matrix.coeffRef(6) = covariance_matrix.coeff(2);
    covariance_matrix.coeffRef(7) = covariance_matrix.coeff(5);
  }
  return (static_cast<unsigned int>(point_count));
}

} // namespace oneapi
} // namespace pcl
