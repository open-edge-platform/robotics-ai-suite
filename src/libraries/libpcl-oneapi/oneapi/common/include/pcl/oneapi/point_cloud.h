/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2010, Willow Garage, Inc.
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
 * $Id$
 *
 */

#pragma once
#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/point_types.h>
#include <pcl/memory.h>
#include <pcl/point_cloud.h>
namespace pcl {
namespace oneapi {
/** \brief Host helper class. Contains several typedefs and some static
 *         functions to help writing portable code (that runs both on host
 *         and device) */
template <typename T>
struct Host {
  // vector type
  using type = std::vector<T>;
};

/** \brief Device helper class. Contains several typedefs and some static
 *         functions to help writing portable code (that runs both on host
 *         and device) */
template <typename T>
struct Device {
  // vector type
  using type = DeviceArray<T>;
};

/** @b PointCloudDev represents an PointCloudDevice object
 * implementation for oneapi processing.
 *
 * This is the most efficient way to perform operations on x86 architectures
 * (using SSE alignment).
 */
template <typename PointT, template <typename> class Storage = Device>
class PointCloudDev {
public:
  using Ptr = shared_ptr<PointCloudDev<PointT, Storage>>;
  using ConstPtr = shared_ptr<const PointCloudDev<PointT, Storage>>;

  PointCloudDev() : width(0), height(0), is_dense(true) {}

  PointCloudDev(std::size_t w, std::size_t h) : is_dense(true)
  {
    width = w;
    height = h;
    points.create(width * height);
  }

  PointCloudDev(std::size_t w, std::size_t h, sycl::queue* queue) : is_dense(true)
  {
    width = w;
    height = h;
    points.create(width * height, queue);
  }

  PointCloudDev(std::size_t size) : is_dense(true)
  {
    width = size;
    height = 1;
    points.create(width * height);
  }

  PointCloudDev(std::size_t size, sycl::queue* queue) : is_dense(true)
  {
    width = size;
    height = 1;
    points.create(width * height, queue);
  }

  PointCloudDev(typename pcl::PointCloud<PointT>::ConstPtr cloud) { upload(cloud); }

  PointCloudDev(typename pcl::PointCloud<PointT>::ConstPtr cloud, sycl::queue* queue)
  {
    upload(cloud, queue);
  }

  void
  create(std::size_t w, std::size_t h)
  {
    width = w;
    height = h;
    is_dense = true;
    points.create(width * height);
  }

  void
  create(std::size_t w, std::size_t h, sycl::queue* queue)
  {
    width = w;
    height = h;
    is_dense = true;
    points.create(width * height, queue);
  }

  void
  upload(typename pcl::PointCloud<PointT>::ConstPtr cloud)
  {
    points.create(cloud->size());
    std::transform(
        cloud->begin(), cloud->end(), points.ptr(), [](PointT p) { return p; });
    width = cloud->width;
    height = cloud->height;
    is_dense = cloud->is_dense;
  }

  void
  upload(typename pcl::PointCloud<PointT>::ConstPtr cloud, sycl::queue* queue)
  {
    points.create(cloud->size(), queue);
    std::transform(
        cloud->begin(), cloud->end(), points.ptr(), [](PointT point) { return point; });
    width = cloud->width;
    height = cloud->height;
    is_dense = cloud->is_dense;
  }

  /** \brief Attaches caller-owned point USM without copying or taking ownership. */
  void
  adopt(PointT* data, std::size_t w, std::size_t h, sycl::queue& queue)
  {
    points.adopt(data, w * h, queue);
    width = w;
    height = h;
    is_dense = true;
  }

  inline void
  download(typename pcl::PointCloud<PointT>& cloud) const
  {
    cloud.points.resize(points.size());
    std::transform(points.ptr(),
                   points.ptr() + points.size(),
                   cloud.begin(),
                   [](PointT p) { return p; });
    cloud.width = width;
    cloud.height = height;
    cloud.is_dense = is_dense;
  }

  /** \brief Copy the cloud to the heap and return a smart pointer
   * Note that deep copy is performed, so avoid using this function on non-empty clouds.
   * The changes of the returned cloud are not mirrored back to this one.
   * \return shared pointer to the copy of the cloud
   */
  inline Ptr
  makeShared() const
  {
    return Ptr(new PointCloudDev<PointT>(*this));
  }

  //////////////////////////////////////////////////////////////////////////////////////
  template <typename OtherStorage>
  inline PointCloudDev&
  operator<<(const OtherStorage& rhs)
  {
    points.resize(rhs.points.size());
    std::copy(rhs.points.begin(), rhs.points.end(), points.begin());

    width = rhs.width;
    height = rhs.height;
    is_dense = rhs.is_dense;
    return (*this);
  }

  //////////////////////////////////////////////////////////////////////////////////////
  inline std::size_t
  size() const
  {
    return points.size();
  }
  inline void
  resize(std::size_t size)
  {
    points.resize(size);
  }
  inline bool
  empty() const
  {
    return points.empty();
  }
  inline const PointT&
  operator[](std::size_t n) const
  {
    return (points[n]);
  }
  inline PointT&
  operator[](std::size_t n)
  {
    return (points[n]);
  }
  inline PointT
  at(int u, int v) const
  {
    if (this->height > 1)
      return (points[v * this->width + u]);
    return (PointT(std::numeric_limits<float>::quiet_NaN(),
                   std::numeric_limits<float>::quiet_NaN(),
                   std::numeric_limits<float>::quiet_NaN(),
                   0));
  }

  //////////////////////////////////////////////////////////////////////////////////////
  inline PointT&
  operator()(int u, int v)
  {
    return (points[v * this->width + u]);
  }
  inline const PointT&
  operator()(int u, int v) const
  {
    return (points[v * this->width + u]);
  }

  /** \brief Removes all points in a cloud and sets the width and height to 0. */
  inline void
  clear()
  {
    points.clear();
    width = 0;
    height = 0;
  }

  /** \brief The point data. */
  typename Storage<PointT>::type points;

  // using iterator = typename Storage<PointT>::type::iterator;

  /** \brief The point cloud width (if organized as an image-structure). */
  unsigned int width;
  /** \brief The point cloud height (if organized as an image-structure). */
  unsigned int height;

  /** \brief True if no points are invalid (e.g., have NaN or Inf values). */
  bool is_dense;
  /** \brief The point cloud header. It contains information about the acquisition time.
   */
  pcl::PCLHeader header;
  /** \brief Sensor acquisition pose (origin/translation). */
  Eigen::Vector4f sensor_origin_ = Eigen::Vector4f::Zero();
  /** \brief Sensor acquisition pose (rotation). */
  Eigen::Quaternionf sensor_orientation_ = Eigen::Quaternionf::Identity();
};
} // namespace oneapi
} // namespace pcl
