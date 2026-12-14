#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Intel Corporation

"""ADBSCAN + Nav2 + Wandering reference pipeline for the Unitree G1 humanoid.

Integrates the `wandering` exploration and costmap pipeline with the G1 hardware
and operator stack from `humanoid_follow_me`:
  1. G1 sensor TF & odometry bridge (`g1_lidar_frames.launch.py` with
     `publish_odom_tf:=true` and `include_base_link:=true`),
  2. 360-degree 2D `/scan` derived from the Livox Mid-360 3D cloud in `pelvis`
     frame via `pointcloud_to_laserscan`,
  3. Selectable SLAM backend (`slam_backend:=slam_toolbox|rtabmap`),
  4. ADBSCAN 3D perception (`adbscan_pointcloud_fusion` + `adbscan_ros2`),
  5. Nav2 stack configured with `ADBScanLayer` and humanoid velocity envelopes,
     routing `/raw_cmd_vel` through `compute_gate` (`allow_idle_enable:=true`),
  6. `wandering_mapper` frontier exploration with return-to-home and bounds,
  7. Web operator dashboard (`operator_dashboard` with `dashboard_profile:=wandering`
     on port 8765).
"""

import os
import shlex

from ament_index_python.packages import PackageNotFoundError, get_package_share_directory
from launch import LaunchDescription
from launch.actions import (
    DeclareLaunchArgument,
    ExecuteProcess,
    IncludeLaunchDescription,
    OpaqueFunction,
    SetEnvironmentVariable,
)
from launch.conditions import IfCondition
from launch.launch_description_sources import PythonLaunchDescriptionSource
from launch.substitutions import LaunchConfiguration, PythonExpression
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue


def include_g1_sensor_frames(context):
    """Include g1_lidar_frames.launch.py when humanoid_follow_me_robot is installed."""
    if LaunchConfiguration("start_sensor_frames").perform(context).lower() != "true":
        return []
    try:
        robot_share = get_package_share_directory("humanoid_follow_me_robot")
    except PackageNotFoundError:
        return []
    use_dlio = LaunchConfiguration("use_dlio_odom").perform(context).lower() == "true"
    return [
        IncludeLaunchDescription(
            PythonLaunchDescriptionSource(
                os.path.join(robot_share, "launch", "g1_lidar_frames.launch.py")
            ),
            launch_arguments={
                "assume_raw_axis_flip": "true",
                "raw_lidar_pitch_deg": LaunchConfiguration("raw_lidar_pitch_deg"),
                "include_base_link": "true",
                "publish_odom_tf": "false" if use_dlio else "true",
                "odometry_topic": LaunchConfiguration("odometry_topic"),
                "odom_frame": "odom",
                "odom_child_frame": LaunchConfiguration("robot_base_frame"),
                "node_output": "log",
            }.items(),
        )
    ]


def launch_remote_g1_receiver(context):
    """Spawn and supervise the on-robot g1_receiver over SSH when start_receiver:=true."""
    if LaunchConfiguration("start_receiver").perform(context).lower() != "true":
        return []
    robot_host = LaunchConfiguration("robot_host").perform(context)
    robot_workspace = LaunchConfiguration("robot_workspace").perform(context)
    backend = LaunchConfiguration("receiver_backend").perform(context)
    max_linear = LaunchConfiguration("max_linear_velocity").perform(context)
    min_linear = LaunchConfiguration("min_linear_velocity").perform(context)
    executable = (
        robot_workspace + "/install/humanoid_follow_me_robot/lib/humanoid_follow_me_robot/"
    )
    receiver_args = [
        "--namespace",
        "/",
        "--backend",
        backend,
        "--interface",
        "eth0",
        "--follow-me",
        "--max-linear-velocity",
        max_linear,
    ]
    pkg_exec = "/opt/ros/jazzy/lib/humanoid_follow_me_robot/g1_tracking_receiver_session"
    ws_site = (
        robot_workspace
        + "/src/humanoid_follow_me_robot/sdk_environment/.venv/lib/python3.12/site-packages"
    )
    xdg_site = (
        "${XDG_DATA_HOME:-$HOME/.local/share}/humanoid_follow_me_robot/"
        "sdk_environment/.venv/lib/python3.12/site-packages"
    )
    remote_script = "\n".join(
        [
            "set -eo pipefail",
            "source /opt/ros/jazzy/setup.bash",
            f"if [[ -f {shlex.quote(robot_workspace + '/install/setup.bash')} ]]; then",
            f"  source {shlex.quote(robot_workspace + '/install/setup.bash')}",
            f"  receiver_exec={shlex.quote(executable + 'g1_tracking_receiver_session')}",
            f"elif [[ -x {pkg_exec} ]]; then",
            f"  receiver_exec={pkg_exec}",
            "else",
            f"  source {shlex.quote(robot_workspace + '/install/setup.bash')}",
            f"  receiver_exec={shlex.quote(executable + 'g1_tracking_receiver_session')}",
            "fi",
            "extra_args=()",
            'if "$receiver_exec" --help 2>&1 | grep -q -- "--clamp-envelope"; then',
            f"  extra_args+=(--min-linear-velocity={shlex.quote(min_linear)} --clamp-envelope)",
            "fi",
            "export ROS_DOMAIN_ID=0 ROS_AUTOMATIC_DISCOVERY_RANGE=SUBNET",
            "export RMW_IMPLEMENTATION=rmw_cyclonedds_cpp",
            "unset ROS_LOCALHOST_ONLY",
            "export CYCLONEDDS_URI="
            + shlex.quote(
                '<CycloneDDS><Domain><General><Interfaces><NetworkInterface name="eth0"/>'
                "</Interfaces></General></Domain></CycloneDDS>"
            ),
            *(
                [
                    'export CYCLONEDDS_HOME="$HOME/.local/opt/cyclonedds-0.10.2"',
                    'export LD_LIBRARY_PATH="$CYCLONEDDS_HOME/lib'
                    '${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"',
                    "sdk_site=" + shlex.quote(ws_site),
                    'if [[ ! -f "$sdk_site/unitree_sdk2py/__init__.py" ]]; then',
                    f'  sdk_site="{xdg_site}"',
                    "fi",
                    'export PYTHONPATH="$sdk_site${PYTHONPATH:+:$PYTHONPATH}"',
                ]
                if backend == "unitree"
                else []
            ),
            'exec /usr/bin/python3 "$receiver_exec" '
            + shlex.join(receiver_args)
            + ' "${extra_args[@]}"',
        ]
    )
    local_supervisor = (
        "set -eo pipefail; "
        "while true; do printf 'ping\\n'; sleep 0.2; done | "
        + shlex.join(
            [
                "ssh",
                "-T",
                "-o",
                "BatchMode=yes",
                "-o",
                "ConnectTimeout=5",
                "-o",
                "ServerAliveInterval=1",
                "-o",
                "ServerAliveCountMax=3",
                robot_host,
                "bash -c " + shlex.quote(remote_script),
            ]
        )
    )
    return [
        ExecuteProcess(
            cmd=["bash", "-c", local_supervisor],
            name="g1_remote_receiver_supervisor",
            output={"both": "log"},
        )
    ]


def generate_launch_description():  # pylint: disable=too-many-locals
    """Bring up the Unitree G1 wandering pipeline with selectable SLAM and web dashboard."""
    bringup_dir = get_package_share_directory("wandering_bringup")

    use_sim_time = LaunchConfiguration("use_sim_time")
    slam_backend = LaunchConfiguration("slam_backend")
    localization = LaunchConfiguration("localization")
    use_realsense_rgbd = LaunchConfiguration("use_realsense_rgbd")
    enable_adbscan = LaunchConfiguration("enable_adbscan")
    start_compute_gate = LaunchConfiguration("start_compute_gate")
    start_dashboard = LaunchConfiguration("start_dashboard")
    start_wandering = LaunchConfiguration("start_wandering")
    dashboard_port = LaunchConfiguration("dashboard_port")
    dashboard_read_only = LaunchConfiguration("dashboard_read_only")
    params_file = LaunchConfiguration("params_file")
    fusion_params_file = LaunchConfiguration("fusion_params_file")
    adbscan_params_file = LaunchConfiguration("adbscan_params_file")
    pointcloud_topic = LaunchConfiguration("pointcloud_topic")
    scan_topic = LaunchConfiguration("scan_topic")
    odometry_topic = LaunchConfiguration("odometry_topic")
    robot_base_frame = LaunchConfiguration("robot_base_frame")
    explore_bound_half_extent_m = LaunchConfiguration("explore_bound_half_extent_m")
    video_interface = LaunchConfiguration("video_interface")

    default_params = os.path.join(bringup_dir, "params", "g1_nav_adbscan.param.yaml")
    default_fusion = os.path.join(bringup_dir, "params", "pointcloud_fusion_g1.yaml")
    default_adbscan = os.path.join(bringup_dir, "params", "adbscan_g1.yaml")
    default_dlio_params = os.path.join(bringup_dir, "params", "dlio_g1.yaml")

    use_dlio_odom = LaunchConfiguration("use_dlio_odom")
    dlio_params_file = LaunchConfiguration("dlio_params_file")
    dlio_backend = LaunchConfiguration("dlio_backend")
    dlio_imu_topic = LaunchConfiguration("dlio_imu_topic")

    # 0) Optional Intel oneAPI DLIO LiDAR-Inertial Odometry (replaces base odom -> pelvis TF).
    dlio_odom = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(bringup_dir, "launch", "dep_dlio_odom.launch.py")
        ),
        condition=IfCondition(use_dlio_odom),
        launch_arguments={
            "use_sim_time": use_sim_time,
            "dlio_params_file": dlio_params_file,
            "dlio_backend": dlio_backend,
            "points_topic": pointcloud_topic,
            "imu_topic": dlio_imu_topic,
            "odom_topic": "/dlio/odom",
            "odom_frame": "odom",
            "base_frame": robot_base_frame,
            "publish_tf": "true",
            "node_output": "log",
        }.items(),
    )

    use_rtabmap = IfCondition(PythonExpression(["'", slam_backend, "' == 'rtabmap'"]))
    is_slam_toolbox = PythonExpression(["'", slam_backend, "' == 'slam_toolbox'"])

    # 1) RTAB-Map SLAM when slam_backend:=rtabmap.
    rtabmap_slam = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(bringup_dir, "launch", "dep_rtabmap_g1.launch.py")
        ),
        condition=use_rtabmap,
        launch_arguments={
            "use_sim_time": use_sim_time,
            "localization": localization,
            "use_realsense_rgbd": use_realsense_rgbd,
            "params_file": params_file,
            "frame_id": robot_base_frame,
            "scan_topic": scan_topic,
            "scan_cloud_topic": "/adbscan/points",
        }.items(),
    )

    # 2) Nav2 stack + optional SLAM Toolbox (all node outputs routed to log files).
    g1_nav2 = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(bringup_dir, "launch", "dep_navigation_g1.launch.py")
        ),
        launch_arguments={
            "use_sim_time": use_sim_time,
            "params_file": params_file,
            "autostart": "true",
            "use_slam_toolbox": is_slam_toolbox,
            "log_level": "error",
        }.items(),
    )

    # 3) ADBSCAN 3D perception (fusion + clustering + markers).
    perception = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(
            os.path.join(bringup_dir, "launch", "dep_adbscan_perception.launch.py")
        ),
        condition=IfCondition(enable_adbscan),
        launch_arguments={
            "use_sim_time": use_sim_time,
            "fusion_params_file": fusion_params_file,
            "adbscan_params_file": adbscan_params_file,
            "namespace": "",
            "scan_topic": scan_topic,
            "cloud_topic": pointcloud_topic,
            "max_obstacle_extent": "0.85",
            "node_output": "log",
        }.items(),
    )

    # 4) Safety command gate (pre-enable capable; routes Nav2 velocity to G1 receiver).
    log_both = {"both": "log"}
    compute_gate = Node(
        condition=IfCondition(start_compute_gate),
        package="humanoid_follow_me_operator",
        executable="compute_gate",
        name="follow_compute_gate",
        output=log_both,
        parameters=[{"allow_idle_enable": True}],
        remappings=[
            ("/follow_me/raw_cmd_vel", "/cmd_vel_nav"),
            ("/operator/lease", "/operator_lease"),
            ("cmd_vel", "/cmd_vel"),
        ],
    )

    # 5) Wandering autonomous frontier exploration node.
    wandering = Node(
        condition=IfCondition(start_wandering),
        package="wandering_app",
        executable="wandering",
        name="wandering_mapper",
        output=log_both,
        parameters=[
            params_file,
            {
                "use_sim_time": ParameterValue(use_sim_time, value_type=bool),
                "robot_base_frame": robot_base_frame,
                "explore_bound_half_extent_m": ParameterValue(
                    explore_bound_half_extent_m, value_type=float
                ),
            },
        ],
    )

    # 6) Wandering web operator dashboard on port 8765.
    dashboard = Node(
        condition=IfCondition(start_dashboard),
        package="humanoid_follow_me_operator",
        executable="operator_dashboard",
        name="wandering_operator_dashboard",
        output=log_both,
        parameters=[
            {
                "port": ParameterValue(dashboard_port, value_type=int),
                "dashboard_profile": "wandering",
                "read_only": ParameterValue(dashboard_read_only, value_type=bool),
                "odometry_topic": odometry_topic,
                "target_frame": robot_base_frame,
                "lidar_topic": pointcloud_topic,
                "video_interface": video_interface,
                "camera_preview_frame": "d435_link",
                "camera_preview_pitch_deg": ParameterValue(
                    PythonExpression(
                        [
                            LaunchConfiguration("viewer_lidar_pitch_deg"),
                            " - (",
                            LaunchConfiguration("raw_lidar_pitch_deg"),
                            ")",
                        ]
                    ),
                    value_type=float,
                ),
                "cloud_preview_pitch_deg": ParameterValue(
                    PythonExpression(
                        [
                            LaunchConfiguration("viewer_lidar_pitch_deg"),
                            " - (",
                            LaunchConfiguration("raw_lidar_pitch_deg"),
                            ")",
                        ]
                    ),
                    value_type=float,
                ),
                "camera_preview_reference_frame": "mid360_link",
                "torso_imu_topic": "/secondary_imu",
                "robot_state_topic": "/lowstate",
            }
        ],
        remappings=[
            ("/follow_me/raw_cmd_vel", "/cmd_vel_nav"),
            ("/operator/lease", "/operator_lease"),
        ],
    )

    return LaunchDescription(
        [
            DeclareLaunchArgument("network_interface", default_value="enp3s0"),
            SetEnvironmentVariable("RMW_IMPLEMENTATION", "rmw_cyclonedds_cpp"),
            SetEnvironmentVariable("RCUTILS_LOGGING_USE_STDOUT", "1"),
            SetEnvironmentVariable(
                "CYCLONEDDS_URI",
                [
                    '<CycloneDDS><Domain><General><Interfaces><NetworkInterface name="',
                    LaunchConfiguration("network_interface"),
                    '"/></Interfaces></General>'
                    "<Discovery><MaxAutoParticipantIndex>120</MaxAutoParticipantIndex></Discovery>"
                    "</Domain></CycloneDDS>",
                ],
            ),
            DeclareLaunchArgument("use_sim_time", default_value="false"),
            DeclareLaunchArgument(
                "slam_backend",
                default_value="slam_toolbox",
                choices=["slam_toolbox", "rtabmap"],
                description="SLAM backend for G1 mapping (slam_toolbox or rtabmap)",
            ),
            DeclareLaunchArgument(
                "localization",
                default_value="false",
                description="Run RTAB-Map in localization mode instead of incremental SLAM",
            ),
            DeclareLaunchArgument(
                "use_realsense_rgbd",
                default_value="true",
                description="Enable RGB-D visual loop closure sync in RTAB-Map",
            ),
            DeclareLaunchArgument("enable_adbscan", default_value="true"),
            DeclareLaunchArgument(
                "use_dlio_odom",
                default_value="false",
                description=(
                    "Use Intel oneAPI DLIO (dlio_ros2) for 3D LiDAR-Inertial odom -> pelvis TF"
                ),
            ),
            DeclareLaunchArgument("dlio_params_file", default_value=default_dlio_params),
            DeclareLaunchArgument("dlio_backend", default_value="auto"),
            DeclareLaunchArgument("dlio_imu_topic", default_value="/utlidar/imu_livox_mid360"),
            DeclareLaunchArgument("start_sensor_frames", default_value="true"),
            DeclareLaunchArgument("start_compute_gate", default_value="true"),
            DeclareLaunchArgument("start_dashboard", default_value="true"),
            DeclareLaunchArgument("start_wandering", default_value="true"),
            DeclareLaunchArgument(
                "start_receiver",
                default_value="false",
                description="Automatically start and supervise the on-robot g1_receiver over SSH",
            ),
            DeclareLaunchArgument(
                "receiver_backend",
                default_value="unitree",
                choices=["unitree", "fake"],
                description="On-robot receiver backend (unitree SDK2 or fake dry-run)",
            ),
            DeclareLaunchArgument("robot_host", default_value="unitree@192.168.123.164"),
            DeclareLaunchArgument(
                "robot_workspace",
                default_value="/home/unitree/src/receiver-check-653c60f1",
            ),
            DeclareLaunchArgument("max_linear_velocity", default_value="0.35"),
            DeclareLaunchArgument("min_linear_velocity", default_value="-0.15"),
            DeclareLaunchArgument("dashboard_port", default_value="8765"),
            DeclareLaunchArgument("dashboard_read_only", default_value="false"),
            DeclareLaunchArgument("params_file", default_value=default_params),
            DeclareLaunchArgument("fusion_params_file", default_value=default_fusion),
            DeclareLaunchArgument("adbscan_params_file", default_value=default_adbscan),
            DeclareLaunchArgument("pointcloud_topic", default_value="/utlidar/cloud_livox_mid360"),
            DeclareLaunchArgument("scan_topic", default_value="/scan"),
            DeclareLaunchArgument("odometry_topic", default_value="/dog_odom"),
            DeclareLaunchArgument("robot_base_frame", default_value="pelvis"),
            DeclareLaunchArgument(
                "raw_lidar_pitch_deg",
                default_value="-14.12",
                description="Provisional raw LiDAR pitch shared with perception TF",
            ),
            DeclareLaunchArgument(
                "viewer_lidar_pitch_deg",
                default_value="-14.12",
                description="Display-only pitch correction applied to rendered 3D point cloud",
            ),
            DeclareLaunchArgument("explore_bound_half_extent_m", default_value="0.0"),
            DeclareLaunchArgument("video_interface", default_value=""),
            OpaqueFunction(function=include_g1_sensor_frames),
            OpaqueFunction(function=launch_remote_g1_receiver),
            dlio_odom,
            rtabmap_slam,
            g1_nav2,
            perception,
            compute_gate,
            wandering,
            dashboard,
        ]
    )
