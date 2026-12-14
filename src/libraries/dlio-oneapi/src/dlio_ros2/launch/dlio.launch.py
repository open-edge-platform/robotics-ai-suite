# Copyright (C) 2026 Intel Corporation
# SPDX-License-Identifier: Apache-2.0

import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    pkg_share = get_package_share_directory('dlio_ros2')
    default_params = os.path.join(pkg_share, 'config', 'dlio_params.yaml')

    return LaunchDescription([
        DeclareLaunchArgument(
            'params_file',
            default_value=default_params,
            description='Path to DLIO ROS 2 parameter YAML file',
        ),
        DeclareLaunchArgument(
            'use_sim_time',
            default_value='false',
            description='Use simulation (/clock) time',
        ),
        DeclareLaunchArgument(
            'points_topic',
            default_value='/points',
            description='Input 3D LiDAR PointCloud2 topic',
        ),
        DeclareLaunchArgument(
            'imu_topic',
            default_value='/imu/data',
            description='Input IMU topic',
        ),
        DeclareLaunchArgument(
            'odom_topic',
            default_value='/odom',
            description='Output nav_msgs/Odometry topic',
        ),
        DeclareLaunchArgument(
            'backend',
            default_value='auto',
            description='Compute backend: auto, oneapi_gpu, oneapi_cpu, cpu_openmp',
        ),
        Node(
            package='dlio_ros2',
            executable='dlio_odom_node',
            name='dlio_odom_node',
            output='screen',
            parameters=[
                LaunchConfiguration('params_file'),
                {
                    'use_sim_time': LaunchConfiguration('use_sim_time'),
                    'backend': LaunchConfiguration('backend'),
                },
            ],
            remappings=[
                ('points', LaunchConfiguration('points_topic')),
                ('imu', LaunchConfiguration('imu_topic')),
                ('odom', LaunchConfiguration('odom_topic')),
            ],
        ),
    ])
