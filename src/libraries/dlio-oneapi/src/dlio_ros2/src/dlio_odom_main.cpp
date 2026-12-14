/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Standalone Multi-Threaded Entry Point for dlio_ros2     *
 *                                                         *
 ***********************************************************/

#include <memory>

#include <rclcpp/rclcpp.hpp>

#include "dlio_ros2/dlio_odom_node.hpp"

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  auto node = std::make_shared<dlio_ros2::DlioOdomNode>();

  // 2 executor threads allow concurrent IMU (200-400 Hz) and LiDAR (10-20 Hz) callbacks.
  rclcpp::executors::MultiThreadedExecutor executor(rclcpp::ExecutorOptions(), 2);
  executor.add_node(node);
  executor.spin();

  rclcpp::shutdown();
  return 0;
}
