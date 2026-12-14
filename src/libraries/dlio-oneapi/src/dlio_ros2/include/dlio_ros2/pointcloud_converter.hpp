/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Zero-PCL ROS 2 PointCloud2 <-> dlio::LidarPoint bridge  *
 *                                                         *
 ***********************************************************/

#pragma once

#include <string>
#include <vector>

#include <dlio/types.hpp>
#include <rclcpp/time.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

namespace dlio_ros2
{

struct ConvertedScan
{
  std::vector<dlio::LidarPoint> points;
  dlio::LidarSensorType detected_sensor{dlio::LidarSensorType::Unknown};
  /// Relative duration from scan start to the last point in seconds (0.0 if untimed).
  double sweep_duration_s{0.0};
};

/// Parse a ROS 2 PointCloud2 directly into dlio::LidarPoint without PCL.
/// When auto_detect_sensor is true, inspects field names ("t", "time", "timestamp",
/// "offset_time") to classify Ouster / Velodyne / Hesai / Livox / Unknown.
ConvertedScan fromPointCloud2(
  const sensor_msgs::msg::PointCloud2 & msg,
  dlio::LidarSensorType sensor_override = dlio::LidarSensorType::Unknown,
  bool auto_detect_sensor = true);

/// Serialize dlio::LidarPoint vector into a dense FLOAT32 (x, y, z, intensity) PointCloud2.
sensor_msgs::msg::PointCloud2 toPointCloud2(
  const std::vector<dlio::LidarPoint> & points, const std::string & frame_id,
  const rclcpp::Time & stamp);

}  // namespace dlio_ros2
