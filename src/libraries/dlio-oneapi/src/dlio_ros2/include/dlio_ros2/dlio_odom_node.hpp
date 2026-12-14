/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Composable ROS 2 Direct LiDAR-Inertial Odometry Node    *
 *                                                         *
 ***********************************************************/

#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>

#include <dlio/odometry.hpp>
#include <geometry_msgs/msg/transform_stamped.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <nav_msgs/msg/path.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/imu.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <std_srvs/srv/trigger.hpp>
#if __has_include(<tf2_ros/buffer.hpp>)
#include <tf2_ros/buffer.hpp>
#include <tf2_ros/transform_broadcaster.hpp>
#include <tf2_ros/transform_listener.hpp>
#else
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_broadcaster.h>
#include <tf2_ros/transform_listener.h>
#endif

namespace dlio_ros2
{

class DlioOdomNode : public rclcpp::Node
{
public:
  explicit DlioOdomNode(const rclcpp::NodeOptions & options = rclcpp::NodeOptions());
  ~DlioOdomNode() override;

private:
  void declareParameters();
  dlio::OdometryConfig loadConfigFromParameters();

  void imuCallback(const sensor_msgs::msg::Imu::ConstSharedPtr & msg);
  void scanCallback(const sensor_msgs::msg::PointCloud2::ConstSharedPtr & msg);
  void resetServiceCallback(
    const std::shared_ptr<std_srvs::srv::Trigger::Request> req,
    std::shared_ptr<std_srvs::srv::Trigger::Response> res);

  void maybeResolveTfExtrinsics(const std::string & sensor_frame, bool is_imu);
  void publishOdometryAndTf(const dlio::OdometryState & state, const rclcpp::Time & stamp);

  std::unique_ptr<dlio::Odometry> odom_;

  // Frame & publishing configuration
  std::string odom_frame_{"odom"};
  std::string base_frame_{"base_link"};
  bool publish_tf_{true};
  bool publish_imu_odom_{true};
  bool publish_path_{false};
  std::size_t max_path_length_{2000};
  bool lookup_tf_extrinsics_{true};

  bool auto_detect_sensor_{true};
  dlio::LidarSensorType sensor_override_{dlio::LidarSensorType::Unknown};
  bool deskew_enabled_{true};
  bool enable_imu_lookahead_{true};
  double imu_lookahead_margin_ms_{5.0};
  double imu_lookahead_timeout_ms_{150.0};

  // Non-blocking IMU -> scan sweep-end synchronization
  std::mutex imu_sync_mtx_;
  std::condition_variable imu_sync_cv_;
  double latest_imu_stamp_{0.0};
  bool shutting_down_{false};

  // Extrinsics tracking
  std::mutex extrinsics_mtx_;
  dlio::Extrinsics extrinsics_{};
  std::atomic<bool> imu_extrinsics_resolved_{false};
  std::atomic<bool> lidar_extrinsics_resolved_{false};

  // Callback groups for concurrent IMU (200-400 Hz) & LiDAR (10-20 Hz) processing
  rclcpp::CallbackGroup::SharedPtr imu_cb_group_;
  rclcpp::CallbackGroup::SharedPtr scan_cb_group_;

  // Subscriptions
  rclcpp::Subscription<sensor_msgs::msg::Imu>::SharedPtr imu_sub_;
  rclcpp::Subscription<sensor_msgs::msg::PointCloud2>::SharedPtr scan_sub_;

  // Publishers
  rclcpp::Publisher<nav_msgs::msg::Odometry>::SharedPtr odom_pub_;
  rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr deskewed_pub_;
  rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr submap_pub_;
  rclcpp::Publisher<nav_msgs::msg::Path>::SharedPtr path_pub_;

  // Reset service
  rclcpp::Service<std_srvs::srv::Trigger>::SharedPtr reset_srv_;

  // TF2
  std::unique_ptr<tf2_ros::Buffer> tf_buffer_;
  std::shared_ptr<tf2_ros::TransformListener> tf_listener_;
  std::unique_ptr<tf2_ros::TransformBroadcaster> tf_broadcaster_;

  // Path buffer
  std::mutex path_mtx_;
  nav_msgs::msg::Path path_msg_;
};

}  // namespace dlio_ros2
