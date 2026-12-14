/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Direct LiDAR-Inertial Odometry (DLIO) — Public Types    *
 * Pure C++17 ABI: no SYCL, PCL, Boost, or Eigen headers.  *
 *                                                         *
 ***********************************************************/

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dlio
{

struct Vec3
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
};

struct Quat
{
  float w{1.0f};
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
};

struct Pose
{
  Vec3 position{};
  Quat orientation{};
};

struct Transform
{
  Vec3 translation{};
  Quat rotation{};
};

struct Extrinsics
{
  Transform base_to_imu{};
  Transform base_to_lidar{};
};

/// Compact 32-byte POD LiDAR point.
/// Consumers can populate whichever per-point timestamp field their sensor
/// provides (or leave them zero when using LidarSensorType::Unknown).
struct alignas(16) LidarPoint
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
  float intensity{0.0f};
  double timestamp{0.0};      // Absolute timestamp in seconds (Hesai/Livox)
  float time_offset_s{0.0f};  // Relative offset from scan start in seconds (Velodyne)
  std::uint32_t t_ns{0};      // Relative offset from scan start in nanoseconds (Ouster)
};

struct ImuSample
{
  double timestamp{0.0};
  Vec3 angular_velocity{};     // rad/s in IMU frame
  Vec3 linear_acceleration{};  // m/s^2 in IMU frame
};

enum class LidarSensorType
{
  Ouster,
  Velodyne,
  Hesai,
  Livox,
  Unknown
};

enum class BackendType
{
  Auto,       // Prefer Intel oneAPI GPU, fall back to oneAPI CPU, then OpenMP CPU
  OneApiGpu,  // Intel oneAPI SYCL GPU (Level Zero preferred)
  OneApiCpu,  // Intel oneAPI SYCL OpenCL CPU
  CpuOpenMP   // Reference CPU OpenMP + nanoflann
};

struct DeviceInfo
{
  std::string id;    // e.g. "oneapi_gpu", "oneapi_gpu_1", "oneapi_cpu", "cpu_openmp"
  std::string name;  // Hardware device description
  BackendType backend{BackendType::CpuOpenMP};
  bool is_gpu{false};
  bool is_cpu{false};
  int device_index{0};
};

struct OdometryConfig
{
  // Backend / execution selection
  BackendType backend{BackendType::Auto};
  int gpu_device_index{0};
  bool allow_cpu_fallback{true};
  int num_threads{4};
  bool verbose{false};

  // Sensor extrinsics (base_link -> imu, base_link -> lidar)
  Extrinsics extrinsics{};

  // Motion deskew & gravity
  bool deskew{true};
  double gravity{9.80665};
  bool time_offset{true};
  bool adaptive_params{true};

  // Keyframe & submap parameters
  double obs_submap_thresh{1.0};
  double obs_keyframe_thresh{1.0};
  double obs_keyframe_lag{1.0};

  double keyframe_thresh_dist{1.0};
  double keyframe_thresh_rot{45.0};

  int submap_knn{10};
  int submap_kcv{10};
  int submap_kcc{10};
  double submap_concave_alpha{2.0};

  bool densemap_filtered{false};
  bool wait_until_move{false};

  // Point cloud preprocessing
  double crop_size{1.0};
  bool vf_use{true};
  double vf_res{0.25};

  // IMU calibration
  bool imu_calibrate{true};
  bool calibrate_gyro{true};
  bool calibrate_accel{true};
  bool gravity_align{true};
  double imu_calib_time{3.0};
  int imu_buffer_size{5000};

  // NanoGICP registration
  int gicp_min_num_points{64};
  int gicp_k_correspondences{20};
  double gicp_max_corr_dist{2.0};
  int gicp_max_iter{32};
  double gicp_transformation_ep{1e-4};
  double gicp_rotation_ep{1e-4};
  double gicp_init_lambda_factor{1e-9};

  // Nonlinear geometric observer gains
  double geo_Kp{4.5};
  double geo_Kv{11.25};
  double geo_Kq{4.0};
  double geo_Kab{2.25};
  double geo_Kgb{1.0};
  double geo_abias_max{5.0};
  double geo_gbias_max{0.5};

  // History recording (disabled by default to keep memory bounded in long-running robots)
  bool record_trajectory{false};
};

struct OdometryState
{
  double timestamp{0.0};
  Pose pose{};        // Base-link pose in odom/world frame
  Pose lidar_pose{};  // LiDAR pose in odom/world frame
  Vec3 linear_velocity_world{};
  Vec3 linear_velocity_body{};
  Vec3 angular_velocity_body{};
  Vec3 gyro_bias{};
  Vec3 accel_bias{};
  bool initialized{false};
  bool imu_calibrated{false};
};

struct FrameTelemetry
{
  double preprocess_ms{0.0};
  double deskew_ms{0.0};
  double voxel_ms{0.0};
  double source_cov_ms{0.0};
  double gicp_align_ms{0.0};
  double keyframe_submap_ms{0.0};
  double geo_observer_ms{0.0};
  double total_frame_ms{0.0};
  std::size_t raw_points{0};
  std::size_t filtered_points{0};
  std::size_t submap_points{0};
  std::size_t num_keyframes{0};
  bool converged{false};
  bool keyframe_added{false};
};

}  // namespace dlio
