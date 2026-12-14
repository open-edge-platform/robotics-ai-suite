#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Intel Corporation

"""Reusable Intel oneAPI DLIO odometry building block for wandering_bringup.

Starts `dlio_ros2` (`dlio_odom_node`) backed by `libdlio.so`, resolving static
TF2 extrinsics (`base_frame -> lidar/imu`) automatically and supporting optional
namespaced `/tf` and `/tf_static` topics (e.g. Clearpath Jackal).
"""

import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue


def _build_dlio_node(context):
    namespace = LaunchConfiguration("namespace").perform(context).strip()
    if namespace == "/":
        namespace = ""

    remappings = [
        ("points", LaunchConfiguration("points_topic").perform(context)),
        ("imu", LaunchConfiguration("imu_topic").perform(context)),
        ("odom", LaunchConfiguration("odom_topic").perform(context)),
        ("deskewed_points", LaunchConfiguration("deskewed_points_topic").perform(context)),
        ("submap", LaunchConfiguration("submap_topic").perform(context)),
    ]
    if namespace:
        ns_prefix = namespace if namespace.startswith("/") else f"/{namespace}"
        remappings.extend(
            [
                ("/tf", f"{ns_prefix}/tf"),
                ("/tf_static", f"{ns_prefix}/tf_static"),
            ]
        )

    node_output = LaunchConfiguration("node_output").perform(context)
    output = {"both": "log"} if node_output == "log" else "screen"

    return [
        Node(
            package="dlio_ros2",
            executable="dlio_odom_node",
            name="dlio_odom_node",
            output=output,
            parameters=[
                LaunchConfiguration("dlio_params_file"),
                {
                    "use_sim_time": ParameterValue(
                        LaunchConfiguration("use_sim_time"), value_type=bool
                    ),
                    "backend": LaunchConfiguration("dlio_backend"),
                    "odom_frame": LaunchConfiguration("odom_frame"),
                    "base_frame": LaunchConfiguration("base_frame"),
                    "publish_tf": ParameterValue(
                        LaunchConfiguration("publish_tf"), value_type=bool
                    ),
                },
            ],
            remappings=remappings,
        )
    ]


def generate_launch_description():
    """Start dlio_odom_node with configurable frames, topics, and backend."""
    bringup_dir = get_package_share_directory("wandering_bringup")
    default_params = os.path.join(bringup_dir, "params", "dlio_g1.yaml")

    return LaunchDescription(
        [
            DeclareLaunchArgument("use_sim_time", default_value="false"),
            DeclareLaunchArgument(
                "dlio_params_file",
                default_value=default_params,
                description="Parameter YAML for dlio_odom_node",
            ),
            DeclareLaunchArgument(
                "dlio_backend",
                default_value="auto",
                description="libdlio compute backend (auto, oneapi_gpu, oneapi_cpu, cpu_openmp)",
            ),
            DeclareLaunchArgument(
                "namespace",
                default_value="",
                description="Optional robot namespace for remapping /tf and /tf_static",
            ),
            DeclareLaunchArgument("points_topic", default_value="/utlidar/cloud_livox_mid360"),
            DeclareLaunchArgument("imu_topic", default_value="/utlidar/imu_livox_mid360"),
            DeclareLaunchArgument("odom_topic", default_value="/dlio/odom"),
            DeclareLaunchArgument("deskewed_points_topic", default_value="/dlio/deskewed_points"),
            DeclareLaunchArgument("submap_topic", default_value="/dlio/submap"),
            DeclareLaunchArgument("odom_frame", default_value="odom"),
            DeclareLaunchArgument("base_frame", default_value="pelvis"),
            DeclareLaunchArgument("publish_tf", default_value="true"),
            DeclareLaunchArgument("node_output", default_value="screen"),
            OpaqueFunction(function=_build_dlio_node),
        ]
    )
