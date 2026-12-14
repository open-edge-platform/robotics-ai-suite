/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Optional header-only PCL adapter for dlio::Odometry     *
 *                                                         *
 ***********************************************************/

#pragma once

#include <cstdint>
#include <type_traits>
#include <vector>

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "dlio/types.hpp"

namespace dlio
{
namespace adapters
{

namespace detail
{

template <typename T, typename = void>
struct HasIntensity : std::false_type
{
};
template <typename T>
struct HasIntensity<T, std::void_t<decltype(std::declval<const T &>().intensity)>> : std::true_type
{
};

template <typename T, typename = void>
struct HasOusterT : std::false_type
{
};
template <typename T>
struct HasOusterT<T, std::void_t<decltype(std::declval<const T &>().t)>> : std::true_type
{
};

template <typename T, typename = void>
struct HasVelodyneTime : std::false_type
{
};
template <typename T>
struct HasVelodyneTime<T, std::void_t<decltype(std::declval<const T &>().time)>> : std::true_type
{
};

template <typename T, typename = void>
struct HasTimestamp : std::false_type
{
};
template <typename T>
struct HasTimestamp<T, std::void_t<decltype(std::declval<const T &>().timestamp)>> : std::true_type
{
};

}  // namespace detail

/// Convert any PCL point cloud (PointXYZ, PointXYZI, Ouster/Velodyne/custom structs)
/// into a contiguous std::vector<dlio::LidarPoint>.
template <typename PointT>
inline std::vector<LidarPoint> fromPclCloud(const pcl::PointCloud<PointT> & cloud)
{
  std::vector<LidarPoint> out;
  out.resize(cloud.points.size());
  for (std::size_t i = 0; i < cloud.points.size(); ++i) {
    const auto & src = cloud.points[i];
    auto & dst = out[i];
    dst.x = src.x;
    dst.y = src.y;
    dst.z = src.z;
    if constexpr (detail::HasIntensity<PointT>::value) {
      dst.intensity = static_cast<float>(src.intensity);
    }
    if constexpr (detail::HasOusterT<PointT>::value) {
      dst.t_ns = static_cast<std::uint32_t>(src.t);
    }
    if constexpr (detail::HasVelodyneTime<PointT>::value) {
      dst.time_offset_s = static_cast<float>(src.time);
    }
    if constexpr (detail::HasTimestamp<PointT>::value) {
      dst.timestamp = static_cast<double>(src.timestamp);
    }
  }
  return out;
}

inline pcl::PointCloud<pcl::PointXYZ>::Ptr toPclPointCloudXYZ(
  const std::vector<LidarPoint> & points)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  cloud->points.resize(points.size());
  for (std::size_t i = 0; i < points.size(); ++i) {
    cloud->points[i].x = points[i].x;
    cloud->points[i].y = points[i].y;
    cloud->points[i].z = points[i].z;
  }
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;
  cloud->is_dense = true;
  return cloud;
}

inline pcl::PointCloud<pcl::PointXYZI>::Ptr toPclPointCloudXYZI(
  const std::vector<LidarPoint> & points)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZI>>();
  cloud->points.resize(points.size());
  for (std::size_t i = 0; i < points.size(); ++i) {
    cloud->points[i].x = points[i].x;
    cloud->points[i].y = points[i].y;
    cloud->points[i].z = points[i].z;
    cloud->points[i].intensity = points[i].intensity;
  }
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;
  cloud->is_dense = true;
  return cloud;
}

}  // namespace adapters
}  // namespace dlio
