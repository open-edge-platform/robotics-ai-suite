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

#include <pcl/oneapi/point_cloud.h>

#include <Eigen/Core>
#include <Eigen/Geometry>

#include <sycl/sycl.hpp>

#include <cstddef>
#include <stdexcept>
#include <vector>

namespace pcl {
namespace oneapi {

namespace detail {

struct AffineTransform3f {
  float r00, r01, r02, tx;
  float r10, r11, r12, ty;
  float r20, r21, r22, tz;

  template <typename Scalar>
  explicit AffineTransform3f(const Eigen::Matrix<Scalar, 4, 4>& m)
  : r00(static_cast<float>(m(0, 0)))
  , r01(static_cast<float>(m(0, 1)))
  , r02(static_cast<float>(m(0, 2)))
  , tx(static_cast<float>(m(0, 3)))
  , r10(static_cast<float>(m(1, 0)))
  , r11(static_cast<float>(m(1, 1)))
  , r12(static_cast<float>(m(1, 2)))
  , ty(static_cast<float>(m(1, 3)))
  , r20(static_cast<float>(m(2, 0)))
  , r21(static_cast<float>(m(2, 1)))
  , r22(static_cast<float>(m(2, 2)))
  , tz(static_cast<float>(m(2, 3)))
  {}
};

} // namespace detail

/** \brief Apply a rigid/affine 4x4 transformation to a device-resident PointCloudDev
 * and write transformed XYZ coordinates directly into a caller-owned USM float buffer
 * on \a queue without host staging.
 *
 * \param[in] cloud_in input device-resident point cloud (device or shared USM)
 * \param[out] d_out caller-owned device or shared USM buffer sized for at least
 * \a cloud_in.size() points at \a out_stride_bytes per point
 * \param[in] transform 4x4 transformation matrix
 * \param[in] queue SYCL queue on which to enqueue the kernel
 * \param[in] out_stride_bytes byte stride between consecutive output points; 0
 * defaults to tightly packed 3 floats (12 bytes). Must be >= 3 * sizeof(float) and a
 * multiple of sizeof(float) when non-zero.
 * \param[in] deps optional SYCL events that must complete before this kernel executes
 * \return SYCL event representing kernel completion
 */
template <typename PointT, typename Scalar>
inline sycl::event
transformPointCloud(const PointCloudDev<PointT>& cloud_in,
                    float* d_out,
                    const Eigen::Matrix<Scalar, 4, 4>& transform,
                    sycl::queue& queue,
                    std::size_t out_stride_bytes = 0,
                    const std::vector<sycl::event>& deps = {})
{
  const std::size_t n = cloud_in.size();
  if (n == 0) {
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return queue.submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }
  if (!d_out) {
    throw std::invalid_argument(
        "pcl::oneapi::transformPointCloud: d_out must not be null");
  }

  const std::size_t stride_bytes =
      (out_stride_bytes == 0) ? (3 * sizeof(float)) : out_stride_bytes;
  if (stride_bytes < 3 * sizeof(float) || (stride_bytes % sizeof(float)) != 0) {
    throw std::invalid_argument(
        "pcl::oneapi::transformPointCloud: out_stride_bytes must be 0 or a multiple "
        "of sizeof(float) >= 3 * sizeof(float)");
  }

  const std::size_t stride_floats = stride_bytes / sizeof(float);
  const PointT* in_ptr = cloud_in.points.ptr();
  const detail::AffineTransform3f t(transform);

  return queue.submit([&](sycl::handler& cgh) {
    if (!deps.empty()) {
      cgh.depends_on(deps);
    }
    cgh.parallel_for(sycl::range<1>(n), [=](sycl::id<1> idx) {
      const std::size_t i = idx[0];
      const PointT& p = in_ptr[i];
      const float x = p.x;
      const float y = p.y;
      const float z = p.z;
      float* out = d_out + i * stride_floats;
      out[0] = t.r00 * x + t.r01 * y + t.r02 * z + t.tx;
      out[1] = t.r10 * x + t.r11 * y + t.r12 * z + t.ty;
      out[2] = t.r20 * x + t.r21 * y + t.r22 * z + t.tz;
    });
  });
}

/** \brief Apply an Eigen::Transform<Scalar, 3, Eigen::Affine> to a PointCloudDev and
 * write transformed XYZ coordinates directly into a caller-owned USM float buffer on
 * \a queue without host staging.
 */
template <typename PointT, typename Scalar>
inline sycl::event
transformPointCloud(const PointCloudDev<PointT>& cloud_in,
                    float* d_out,
                    const Eigen::Transform<Scalar, 3, Eigen::Affine>& transform,
                    sycl::queue& queue,
                    std::size_t out_stride_bytes = 0,
                    const std::vector<sycl::event>& deps = {})
{
  return transformPointCloud(
      cloud_in, d_out, transform.matrix(), queue, out_stride_bytes, deps);
}

/** \brief Apply a rigid/affine 4x4 transformation to a device-resident PointCloudDev
 * directly on \a queue without host staging. Supports in-place transformation and
 * reuses \a cloud_out storage without reallocation when already large enough.
 *
 * \param[in] cloud_in input device-resident point cloud
 * \param[out] cloud_out output device-resident point cloud (may alias \a cloud_in)
 * \param[in] transform 4x4 transformation matrix
 * \param[in] queue SYCL queue on which to enqueue the kernel
 * \param[in] deps optional SYCL events that must complete before this kernel executes
 * \return SYCL event representing kernel completion
 */
template <typename PointT, typename Scalar>
inline sycl::event
transformPointCloud(const PointCloudDev<PointT>& cloud_in,
                    PointCloudDev<PointT>& cloud_out,
                    const Eigen::Matrix<Scalar, 4, 4>& transform,
                    sycl::queue& queue,
                    const std::vector<sycl::event>& deps = {})
{
  const std::size_t n = cloud_in.size();
  cloud_out.width = cloud_in.width;
  cloud_out.height = cloud_in.height;
  cloud_out.is_dense = cloud_in.is_dense;
  if (n == 0) {
    if (&cloud_in != &cloud_out) {
      cloud_out.clear();
    }
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return queue.submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }

  if (&cloud_in != &cloud_out) {
    if (!cloud_out.points.empty() &&
        cloud_out.points.getQueue().get_context() != queue.get_context()) {
      cloud_out.points.release();
    }
    if (cloud_out.points.size() < n) {
      const auto alloc_type =
          sycl::get_pointer_type(cloud_in.points.ptr(), queue.get_context());
      if (alloc_type == sycl::usm::alloc::device) {
        cloud_out.points.create(n, DEVICE_MEMORY, &queue);
      }
      else {
        cloud_out.points.create(n, &queue);
      }
    }
    else if (cloud_out.points.size() > n) {
      cloud_out.points.resize(n);
    }
  }

  const PointT* in_ptr = cloud_in.points.ptr();
  PointT* out_ptr = cloud_out.points.ptr();
  const detail::AffineTransform3f t(transform);

  return queue.submit([&](sycl::handler& cgh) {
    if (!deps.empty()) {
      cgh.depends_on(deps);
    }
    cgh.parallel_for(sycl::range<1>(n), [=](sycl::id<1> idx) {
      const std::size_t i = idx[0];
      PointT p = in_ptr[i];
      const float x = p.x;
      const float y = p.y;
      const float z = p.z;
      p.x = t.r00 * x + t.r01 * y + t.r02 * z + t.tx;
      p.y = t.r10 * x + t.r11 * y + t.r12 * z + t.ty;
      p.z = t.r20 * x + t.r21 * y + t.r22 * z + t.tz;
      out_ptr[i] = p;
    });
  });
}

/** \brief Apply an Eigen::Transform<Scalar, 3, Eigen::Affine> to a PointCloudDev
 * directly on \a queue without host staging.
 */
template <typename PointT, typename Scalar>
inline sycl::event
transformPointCloud(const PointCloudDev<PointT>& cloud_in,
                    PointCloudDev<PointT>& cloud_out,
                    const Eigen::Transform<Scalar, 3, Eigen::Affine>& transform,
                    sycl::queue& queue,
                    const std::vector<sycl::event>& deps = {})
{
  return transformPointCloud(cloud_in, cloud_out, transform.matrix(), queue, deps);
}

} // namespace oneapi
} // namespace pcl
