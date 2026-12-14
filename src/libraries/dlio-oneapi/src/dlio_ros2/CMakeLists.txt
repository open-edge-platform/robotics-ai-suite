# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.16)
project(dlio_ros2 VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(dlio CONFIG REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(nav_msgs REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_components REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(std_srvs REQUIRED)
find_package(tf2 REQUIRED)
find_package(tf2_ros REQUIRED)

set(ROS_DEPENDENCIES
  geometry_msgs
  nav_msgs
  rclcpp
  rclcpp_components
  sensor_msgs
  std_srvs
  tf2
  tf2_ros
)

# Pure-C++ PointCloud2 <-> dlio::LidarPoint converter (zero PCL dependency)
add_library(dlio_ros2_converter SHARED
  src/pointcloud_converter.cpp
)
target_include_directories(dlio_ros2_converter PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(dlio_ros2_converter PUBLIC dlio::dlio)
if(COMMAND ament_target_dependencies)
  ament_target_dependencies(dlio_ros2_converter PUBLIC rclcpp sensor_msgs)
else()
  target_link_libraries(dlio_ros2_converter PUBLIC
    rclcpp::rclcpp
    ${sensor_msgs_TARGETS}
  )
endif()

# Composable ROS 2 DLIO Odometry Node
add_library(dlio_ros2_node SHARED
  src/dlio_odom_node.cpp
)
target_include_directories(dlio_ros2_node PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(dlio_ros2_node PUBLIC
  dlio_ros2_converter
  dlio::dlio
)
if(COMMAND ament_target_dependencies)
  ament_target_dependencies(dlio_ros2_node PUBLIC ${ROS_DEPENDENCIES})
else()
  target_link_libraries(dlio_ros2_node PUBLIC
    rclcpp::rclcpp
    rclcpp_components::component
    tf2::tf2
    tf2_ros::tf2_ros
    ${geometry_msgs_TARGETS}
    ${nav_msgs_TARGETS}
    ${sensor_msgs_TARGETS}
    ${std_srvs_TARGETS}
  )
endif()

rclcpp_components_register_nodes(dlio_ros2_node "dlio_ros2::DlioOdomNode")

# Standalone multi-threaded executable
add_executable(dlio_odom_node
  src/dlio_odom_main.cpp
)
target_link_libraries(dlio_odom_node PRIVATE dlio_ros2_node)

install(TARGETS dlio_ros2_converter dlio_ros2_node
  EXPORT export_${PROJECT_NAME}
  ARCHIVE DESTINATION lib
  LIBRARY DESTINATION lib
  RUNTIME DESTINATION bin
)

install(TARGETS dlio_odom_node
  DESTINATION lib/${PROJECT_NAME}
)

install(DIRECTORY include/
  DESTINATION include
)

install(DIRECTORY config launch
  DESTINATION share/${PROJECT_NAME}
  PATTERN "__pycache__" EXCLUDE
  PATTERN "*.pyc" EXCLUDE
)

if(BUILD_TESTING)
  find_package(ament_cmake_gtest REQUIRED)
  ament_add_gtest(test_pointcloud_converter test/test_pointcloud_converter.cpp)
  target_link_libraries(test_pointcloud_converter dlio_ros2_converter)
endif()

ament_export_include_directories(include)
ament_export_targets(export_${PROJECT_NAME} HAS_LIBRARY_TARGET)
ament_export_dependencies(dlio ${ROS_DEPENDENCIES})

ament_package()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake")
  include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake)
  configure_ros_debian_package_with_metadata(
    PACKAGE_NAME "ros-${ROS_DISTRO}-dlio-ros2"
    DESCRIPTION "ROS 2 wrapper node for Direct LiDAR-Inertial Odometry (libdlio)"
    CONTACT "ECI Maintainer <eci-maintainer@intel.com>"
    BUILD_DEPENDS
      "build-essential"
      "cmake"
      "ninja-build"
      "ros-${ROS_DISTRO}-ament-cmake"
      "ros-${ROS_DISTRO}-ament-cmake-gtest"
      "ros-${ROS_DISTRO}-geometry-msgs"
      "ros-${ROS_DISTRO}-nav-msgs"
      "ros-${ROS_DISTRO}-rclcpp"
      "ros-${ROS_DISTRO}-rclcpp-components"
      "ros-${ROS_DISTRO}-sensor-msgs"
      "ros-${ROS_DISTRO}-std-srvs"
      "ros-${ROS_DISTRO}-tf2"
      "ros-${ROS_DISTRO}-tf2-ros"
      "libdlio-oneapi"
    DEPENDS
      "ros-${ROS_DISTRO}-geometry-msgs"
      "ros-${ROS_DISTRO}-nav-msgs"
      "ros-${ROS_DISTRO}-rclcpp"
      "ros-${ROS_DISTRO}-rclcpp-components"
      "ros-${ROS_DISTRO}-sensor-msgs"
      "ros-${ROS_DISTRO}-std-srvs"
      "ros-${ROS_DISTRO}-tf2"
      "ros-${ROS_DISTRO}-tf2-ros"
      "libdlio-oneapi"
  )
endif()
