#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Intel Corporation

"""Start Gazebo Sim with the TurtleBot3 Waffle RGB-D composition example."""

import os

from ament_index_python.packages import get_package_prefix, get_package_share_directory
from launch import LaunchDescription
from launch.actions import (
    AppendEnvironmentVariable,
    DeclareLaunchArgument,
    ExecuteProcess,
    IncludeLaunchDescription,
    SetEnvironmentVariable,
    Shutdown,
)
from launch.conditions import IfCondition, UnlessCondition
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import LaunchConfiguration, PythonExpression
from launch_ros.actions import Node


def generate_launch_description():  # pylint: disable=too-many-locals
    """Start the TurtleBot world, robot base interfaces, and RGB-D model."""
    bringup_dir = get_package_share_directory("wandering_bringup")
    turtlebot3_dir = get_package_share_directory("turtlebot3_gazebo")
    gz_executable = os.path.join(
        get_package_prefix("gz_tools_vendor"), "opt", "gz_tools_vendor", "bin", "gz"
    )

    use_sim_time = LaunchConfiguration("use_sim_time")
    use_dlio_odom = LaunchConfiguration("use_dlio_odom")
    gui = LaunchConfiguration("gui")
    world = LaunchConfiguration("world")
    x_pose = LaunchConfiguration("x_pose")
    y_pose = LaunchConfiguration("y_pose")
    yaw = LaunchConfiguration("yaw")

    default_world = os.path.join(turtlebot3_dir, "worlds", "turtlebot3_world.world")
    stock_bridge_config = os.path.join(turtlebot3_dir, "params", "turtlebot3_waffle_bridge.yaml")
    dlio_bridge_config = os.path.join(bringup_dir, "params", "turtlebot3_waffle_dlio_bridge.yaml")
    base_bridge_config = PythonExpression(
        [
            "'",
            dlio_bridge_config,
            "' if '",
            use_dlio_odom,
            "'.lower() == 'true' else '",
            stock_bridge_config,
            "'",
        ]
    )
    rgbd_model = os.path.join(bringup_dir, "models", "turtlebot3_waffle_rgbd", "model.sdf")
    dlio_model = os.path.join(bringup_dir, "models", "turtlebot3_waffle_rgbd_dlio", "model.sdf")
    selected_model = PythonExpression(
        [
            "'",
            dlio_model,
            "' if '",
            use_dlio_odom,
            "'.lower() == 'true' else '",
            rgbd_model,
            "'",
        ]
    )

    gazebo_gui = ExecuteProcess(
        cmd=["ruby", gz_executable, "sim", "-r", "-v2", world],
        name="gazebo",
        condition=IfCondition(gui),
        output="screen",
        on_exit=Shutdown(),
    )

    gazebo_headless = ExecuteProcess(
        cmd=["ruby", gz_executable, "sim", "-r", "-v2", "-s", world],
        name="gazebo",
        condition=UnlessCondition(gui),
        output="screen",
        on_exit=Shutdown(),
    )

    robot_state_publisher = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(turtlebot3_dir, "launch", "robot_state_publisher.launch.py")
        ),
        launch_arguments={"use_sim_time": use_sim_time}.items(),
    )

    spawn = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(bringup_dir, "launch", "dep_spawn_rgbd_robot.launch.py")
        ),
        launch_arguments={
            "model_file": selected_model,
            "entity_name": "waffle_rgbd",
            "x_pose": x_pose,
            "y_pose": y_pose,
            "yaw": yaw,
        }.items(),
    )

    base_bridge = Node(
        package="ros_gz_bridge",
        executable="parameter_bridge",
        name="turtlebot3_base_bridge",
        output="screen",
        parameters=[{"config_file": base_bridge_config, "use_sim_time": use_sim_time}],
    )

    lidar3d_tf = Node(
        condition=IfCondition(use_dlio_odom),
        package="tf2_ros",
        executable="static_transform_publisher",
        name="lidar3d_static_tf",
        arguments=[
            "--x",
            "0.0",
            "--y",
            "0.0",
            "--z",
            "0.25",
            "--frame-id",
            "base_link",
            "--child-frame-id",
            "lidar3d_link",
        ],
        parameters=[{"use_sim_time": use_sim_time}],
    )

    imu_alias_tf = Node(
        condition=IfCondition(use_dlio_odom),
        package="tf2_ros",
        executable="static_transform_publisher",
        name="imu_alias_static_tf",
        arguments=[
            "--frame-id",
            "imu_link",
            "--child-frame-id",
            "waffle_rgbd/imu_link/tb3_imu",
        ],
        parameters=[{"use_sim_time": use_sim_time}],
    )

    return LaunchDescription(
        [
            SetEnvironmentVariable("TURTLEBOT3_MODEL", "waffle"),
            # Prepend so these models win over any pre-existing entries in the
            # user's GZ_SIM_RESOURCE_PATH: other installed packages may ship a
            # Gazebo-classic turtlebot3_waffle whose "ray" lidar is rejected by
            # modern Gazebo, silently leaving /scan without data.
            AppendEnvironmentVariable(
                "GZ_SIM_RESOURCE_PATH", os.path.join(bringup_dir, "models"), prepend=True
            ),
            AppendEnvironmentVariable(
                "GZ_SIM_RESOURCE_PATH", os.path.join(turtlebot3_dir, "models"), prepend=True
            ),
            DeclareLaunchArgument("use_sim_time", default_value="true"),
            DeclareLaunchArgument(
                "use_dlio_odom",
                default_value="false",
                description="Spawn 3D GPU LiDAR payload and redirect wheel TF for DLIO odometry",
            ),
            DeclareLaunchArgument(
                "gui",
                default_value="false",
                description="Start the Gazebo graphical client",
            ),
            DeclareLaunchArgument("world", default_value=default_world),
            DeclareLaunchArgument("x_pose", default_value="-2.0"),
            DeclareLaunchArgument("y_pose", default_value="-0.5"),
            DeclareLaunchArgument("yaw", default_value="0.0"),
            gazebo_gui,
            gazebo_headless,
            robot_state_publisher,
            spawn,
            base_bridge,
            lidar3d_tf,
            imu_alias_tf,
        ]
    )
