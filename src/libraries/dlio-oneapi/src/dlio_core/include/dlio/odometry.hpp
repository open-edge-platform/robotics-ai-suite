/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Direct LiDAR-Inertial Odometry (DLIO) — Public API      *
 * Pure C++17 Pimpl facade; linkable from GCC, Clang, or   *
 * Intel icpx without -fsycl or PCL/SYCL headers.          *
 *                                                         *
 ***********************************************************/

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "dlio/types.hpp"

#if defined(_WIN32) || defined(__CYGWIN__)
#if defined(DLIO_BUILDING_SHARED)
#define DLIO_API __declspec(dllexport)
#elif defined(DLIO_USING_SHARED)
#define DLIO_API __declspec(dllimport)
#else
#define DLIO_API
#endif
#else
#define DLIO_API __attribute__((visibility("default")))
#endif

namespace dlio
{

/// Thread-safe, hardware-accelerated Direct LiDAR-Inertial Odometry engine.
///
/// Typical usage:
///   dlio::OdometryConfig cfg;
///   cfg.backend = dlio::BackendType::Auto;
///   dlio::Odometry odom(cfg);
///   // In IMU callback (e.g. 200-400 Hz):
///   auto imu_state = odom.processImu(imu_sample);
///   // In LiDAR callback (e.g. 10-20 Hz):
///   auto telemetry = odom.processScan(stamp, points.data(), points.size());
class DLIO_API Odometry
{
public:
  explicit Odometry(const OdometryConfig & config = OdometryConfig{});
  ~Odometry();

  Odometry(Odometry &&) noexcept;
  Odometry & operator=(Odometry &&) noexcept;

  Odometry(const Odometry &) = delete;
  Odometry & operator=(const Odometry &) = delete;

  /// Enumerate all available compute backends/devices at runtime.
  static std::vector<DeviceInfo> availableDevices();

  /// Returns true if this build was compiled with Intel oneAPI SYCL acceleration.
  static bool hasOneApiSupport();

  /// Active backend and hardware device name selected for this instance.
  BackendType activeBackend() const;
  std::string activeDeviceName() const;

  /// Reset odometry state, keyframes, submap, and IMU calibration.
  void reset();

  /// Update base_link -> IMU and base_link -> LiDAR extrinsics.
  void setExtrinsics(const Extrinsics & extrinsics);

  /// Set maximum host CPU worker threads (OpenMP / fallback).
  void setNumThreads(int num_threads);

  /// Ingest a single IMU measurement (thread-safe with processScan).
  /// Returns the latest IMU-propagated odometry state.
  OdometryState processImu(const ImuSample & sample);

  /// Ingest a raw LiDAR scan (thread-safe with processImu).
  FrameTelemetry processScan(
    double header_timestamp, const LidarPoint * points, std::size_t num_points,
    LidarSensorType sensor = LidarSensorType::Ouster);

  /// Convenience overload taking a std::vector<LidarPoint>.
  FrameTelemetry processScan(
    double header_timestamp, const std::vector<LidarPoint> & points,
    LidarSensorType sensor = LidarSensorType::Ouster);

  /// Thread-safe snapshot of the current odometry state.
  OdometryState state() const;

  /// Current LiDAR pose in odom/world frame.
  Pose lidarPose() const;

  /// Number of keyframes accumulated in the local map.
  std::size_t numKeyframes() const;

  /// Retrieve the latest deskewed, voxel-filtered scan (in world/odom frame).
  /// On GPU backends this triggers a lazy host download only when called.
  std::vector<LidarPoint> getDeskewedScan() const;

  /// Retrieve the current local submap points (in world/odom frame).
  std::vector<LidarPoint> getSubmapPoints() const;

  /// Recorded trajectory poses (populated only when config.record_trajectory is true).
  std::vector<Pose> trajectory() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dlio
