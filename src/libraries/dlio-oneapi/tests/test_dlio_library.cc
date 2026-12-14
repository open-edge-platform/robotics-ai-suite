/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Public C++17 Library Tests for dlio::Odometry           *
 * Deliberately includes ONLY <dlio/odometry.hpp> (no      *
 * SYCL, PCL, Boost, or Eigen headers).                    *
 *                                                         *
 ***********************************************************/

#include "dlio/odometry.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace
{

struct SyntheticData
{
  std::vector<dlio::ImuSample> imu;
  std::vector<std::pair<double, std::vector<dlio::LidarPoint>>> scans;
};

// Lightweight PCL/Eigen-free synthetic corridor + smooth forward motion
SyntheticData generatePureCppSequence(
  int num_scans = 8, std::size_t pts_per_scan = 4000, double calib_time = 0.3)
{
  SyntheticData data;

  // Generate structured 3D corridor (floor, two walls, cross-baffles)
  std::vector<dlio::Vec3> world;
  world.reserve(pts_per_scan);
  std::mt19937 gen(42);
  std::uniform_real_distribution<float> noise(-0.004f, 0.004f);

  const std::size_t n_floor = pts_per_scan / 3;
  const std::size_t n_walls = pts_per_scan / 3;
  const std::size_t n_baffles = pts_per_scan - n_floor - n_walls;

  const std::size_t fx = static_cast<std::size_t>(std::sqrt(n_floor * 3.0));
  const std::size_t fy = std::max<std::size_t>(1, n_floor / std::max<std::size_t>(1, fx));
  for (std::size_t i = 0; i < n_floor; ++i) {
    float x = -6.0f + 28.0f * (static_cast<float>(i % fx) / static_cast<float>(fx));
    float y = -5.0f + 10.0f * (static_cast<float>((i / fx) % fy) / static_cast<float>(fy));
    world.push_back({x + noise(gen), y + noise(gen), noise(gen)});
  }

  const std::size_t n_half = n_walls / 2;
  const std::size_t wx = static_cast<std::size_t>(std::sqrt(n_half * 4.0));
  const std::size_t wz = std::max<std::size_t>(1, n_half / std::max<std::size_t>(1, wx));
  for (std::size_t side = 0; side < 2; ++side) {
    float y_wall = (side == 0) ? -5.0f : 5.0f;
    for (std::size_t i = 0; i < n_half; ++i) {
      float x = -6.0f + 28.0f * (static_cast<float>(i % wx) / static_cast<float>(wx));
      float z = 4.0f * (static_cast<float>((i / wx) % wz) / static_cast<float>(wz));
      world.push_back({x + noise(gen), y_wall + noise(gen), z + noise(gen)});
    }
  }

  for (std::size_t i = 0; i < n_baffles; ++i) {
    int b = static_cast<int>(i % 4);
    float x = 2.0f + 5.0f * static_cast<float>(b);
    float y = -4.5f + 9.0f * (static_cast<float>((i / 4) % 40) / 40.0f);
    float z = 3.5f * (static_cast<float>((i / 160) % 20) / 20.0f);
    world.push_back({x + noise(gen), y + noise(gen), z + noise(gen)});
  }

  const double scan_dt = 0.1;
  const double imu_dt = 1.0 / 400.0;
  const double total_time = calib_time + num_scans * scan_dt + 0.2;

  auto pos_at = [calib_time](double t) -> dlio::Vec3 {
    if (t <= calib_time) return {0.0f, 0.0f, 0.0f};
    double tau = t - calib_time;
    return {
      static_cast<float>(0.5 * 1.6 * tau * tau),
      static_cast<float>(0.2 * (1.0 - std::cos(0.5 * tau))), 0.0f};
  };

  auto acc_at = [calib_time](double t) -> dlio::Vec3 {
    if (t <= calib_time) return {0.0f, 0.0f, 9.80665f};
    double tau = t - calib_time;
    return {1.6f, static_cast<float>(0.2 * 0.25 * std::cos(0.5 * tau)), 9.80665f};
  };

  for (double t = 0.0; t <= total_time; t += imu_dt) {
    dlio::ImuSample s;
    s.timestamp = t;
    s.angular_velocity = {0.0f, 0.0f, 0.0f};
    s.linear_acceleration = acc_at(t);
    data.imu.push_back(s);
  }

  for (int k = 0; k < num_scans; ++k) {
    double header_t = calib_time + 0.05 + k * scan_dt;
    std::vector<dlio::LidarPoint> scan;
    scan.reserve(world.size());
    for (std::size_t i = 0; i < world.size(); ++i) {
      double rel_s = scan_dt * (static_cast<double>(i % 64) / 64.0);
      auto p = pos_at(header_t + rel_s);
      dlio::LidarPoint pt;
      pt.x = world[i].x - p.x;
      pt.y = world[i].y - p.y;
      pt.z = world[i].z - p.z;
      pt.intensity = 100.0f;
      pt.t_ns = static_cast<std::uint32_t>(rel_s * 1e9);
      pt.time_offset_s = static_cast<float>(rel_s);
      pt.timestamp = header_t + rel_s;
      scan.push_back(pt);
    }
    data.scans.emplace_back(header_t, std::move(scan));
  }

  return data;
}

float vecDist(const dlio::Vec3 & a, const dlio::Vec3 & b)
{
  const float dx = a.x - b.x;
  const float dy = a.y - b.y;
  const float dz = a.z - b.z;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

TEST(DlioLibraryTest, DeviceDiscoveryListsCpu)
{
  const auto devices = dlio::Odometry::availableDevices();
  ASSERT_FALSE(devices.empty());

  bool found_cpu = false;
  for (const auto & d : devices) {
    if (d.backend == dlio::BackendType::CpuOpenMP) {
      found_cpu = true;
    }
  }
  EXPECT_TRUE(found_cpu);
}

TEST(DlioLibraryTest, CpuAndAutoBackendParityAndOutputs)
{
  const auto seq = generatePureCppSequence(8, 4500, 0.3);

  dlio::OdometryConfig cpu_cfg;
  cpu_cfg.backend = dlio::BackendType::CpuOpenMP;
  cpu_cfg.imu_calib_time = 0.3;
  cpu_cfg.num_threads = 4;
  cpu_cfg.record_trajectory = true;

  dlio::Odometry odom_cpu(cpu_cfg);
  EXPECT_EQ(odom_cpu.activeBackend(), dlio::BackendType::CpuOpenMP);

  std::size_t imu_idx = 0;
  for (const auto & s : seq.scans) {
    while (imu_idx < seq.imu.size() && seq.imu[imu_idx].timestamp <= s.first + 0.1) {
      odom_cpu.processImu(seq.imu[imu_idx++]);
    }
    auto fb = odom_cpu.processScan(s.first, s.second, dlio::LidarSensorType::Ouster);
    EXPECT_TRUE(fb.converged);
  }

  EXPECT_GT(odom_cpu.numKeyframes(), 0u);
  EXPECT_FALSE(odom_cpu.trajectory().empty());
  EXPECT_FALSE(odom_cpu.getDeskewedScan().empty());
  EXPECT_FALSE(odom_cpu.getSubmapPoints().empty());

  // Now run Auto backend (selects Intel oneAPI GPU when present) with bounded history
  dlio::OdometryConfig auto_cfg = cpu_cfg;
  auto_cfg.backend = dlio::BackendType::Auto;
  auto_cfg.record_trajectory = false;

  dlio::Odometry odom_auto(auto_cfg);
  std::size_t a_imu_idx = 0;
  for (const auto & s : seq.scans) {
    while (a_imu_idx < seq.imu.size() && seq.imu[a_imu_idx].timestamp <= s.first + 0.1) {
      odom_auto.processImu(seq.imu[a_imu_idx++]);
    }
    auto fb = odom_auto.processScan(s.first, s.second, dlio::LidarSensorType::Ouster);
    EXPECT_TRUE(fb.converged) << "Active device: " << odom_auto.activeDeviceName();
  }

  EXPECT_TRUE(odom_auto.trajectory().empty());  // record_trajectory=false keeps history bounded
  EXPECT_FALSE(odom_auto.getDeskewedScan().empty());
  EXPECT_FALSE(odom_auto.getSubmapPoints().empty());

  const float drift = vecDist(odom_cpu.state().pose.position, odom_auto.state().pose.position);
  EXPECT_LT(drift, 0.15f) << "Drift between CPU and " << odom_auto.activeDeviceName();

  // Verify reset clears state and keyframes cleanly
  odom_auto.reset();
  EXPECT_EQ(odom_auto.numKeyframes(), 0u);
  EXPECT_FALSE(odom_auto.state().initialized);
}

TEST(DlioLibraryTest, ExtrinsicsAndConcurrentImuScanThreadSafety)
{
  const auto seq = generatePureCppSequence(5, 3000, 0.3);

  dlio::OdometryConfig cfg;
  cfg.backend = dlio::BackendType::Auto;
  cfg.imu_calib_time = 0.3;
  cfg.num_threads = 2;
  cfg.extrinsics.base_to_lidar.translation = {0.2f, 0.0f, 0.3f};
  cfg.extrinsics.base_to_imu.translation = {0.05f, 0.0f, 0.1f};

  dlio::Odometry odom(cfg);

  // Feed initial calibration IMU samples before concurrent threads start
  std::size_t split = 0;
  while (split < seq.imu.size() && seq.imu[split].timestamp <= 0.35) {
    odom.processImu(seq.imu[split++]);
  }

  std::atomic<bool> done{false};
  std::thread imu_thread([&]() {
    for (std::size_t i = split; i < seq.imu.size(); ++i) {
      auto st = odom.processImu(seq.imu[i]);
      EXPECT_TRUE(std::isfinite(st.pose.position.x));
    }
    done.store(true);
  });

  std::thread scan_thread([&]() {
    for (const auto & s : seq.scans) {
      auto fb = odom.processScan(s.first, s.second, dlio::LidarSensorType::Ouster);
      EXPECT_GE(fb.raw_points, 0u);
      auto st = odom.state();
      EXPECT_TRUE(std::isfinite(st.pose.position.x));
    }
  });

  imu_thread.join();
  scan_thread.join();
  EXPECT_TRUE(done.load());
}

TEST(DlioLibraryTest, SensorFormatsVelodyneHesaiUnknown)
{
  const auto seq = generatePureCppSequence(6, 4000, 0.3);

  const std::vector<dlio::LidarSensorType> sensors = {
    dlio::LidarSensorType::Velodyne,
    dlio::LidarSensorType::Hesai,
    dlio::LidarSensorType::Unknown,
  };

  for (const auto sensor : sensors) {
    dlio::OdometryConfig cpu_cfg;
    cpu_cfg.backend = dlio::BackendType::CpuOpenMP;
    cpu_cfg.imu_calib_time = 0.3;
    cpu_cfg.num_threads = 4;

    dlio::OdometryConfig auto_cfg = cpu_cfg;
    auto_cfg.backend = dlio::BackendType::Auto;

    dlio::Odometry odom_cpu(cpu_cfg);
    dlio::Odometry odom_auto(auto_cfg);

    std::size_t imu_idx = 0;
    for (const auto & s : seq.scans) {
      while (imu_idx < seq.imu.size() && seq.imu[imu_idx].timestamp <= s.first + 0.1) {
        odom_cpu.processImu(seq.imu[imu_idx]);
        odom_auto.processImu(seq.imu[imu_idx]);
        imu_idx++;
      }

      // For Unknown sensor, zero out all per-point timestamps to simulate Gazebo PointCloud2
      auto scan_copy = s.second;
      if (sensor == dlio::LidarSensorType::Unknown) {
        for (auto & pt : scan_copy) {
          pt.t_ns = 0;
          pt.time_offset_s = 0.0f;
          pt.timestamp = 0.0;
        }
      }

      const auto fb_cpu = odom_cpu.processScan(s.first, scan_copy, sensor);
      const auto fb_auto = odom_auto.processScan(s.first, scan_copy, sensor);
      EXPECT_TRUE(fb_cpu.converged) << "CPU failed for sensor=" << static_cast<int>(sensor);
      EXPECT_TRUE(fb_auto.converged) << "Auto (" << odom_auto.activeDeviceName()
                                     << ") failed for sensor=" << static_cast<int>(sensor);
    }

    const float drift = vecDist(odom_cpu.state().pose.position, odom_auto.state().pose.position);
    EXPECT_LT(drift, 0.20f) << "CPU vs Auto drift too large for sensor="
                            << static_cast<int>(sensor);
  }
}

TEST(DlioLibraryTest, DefensiveInputsAndStartupOrdering)
{
  for (const auto backend : {dlio::BackendType::CpuOpenMP, dlio::BackendType::Auto}) {
    dlio::OdometryConfig cfg;
    cfg.backend = backend;
    cfg.imu_calib_time = 0.2;
    cfg.crop_size = 1.0;
    cfg.num_threads = 2;

    dlio::Odometry odom(cfg);

    // 1. Scan arriving before any IMU
    std::vector<dlio::LidarPoint> small_scan(10);
    for (std::size_t i = 0; i < small_scan.size(); ++i) {
      small_scan[i].x = 5.0f + static_cast<float>(i) * 0.1f;
      small_scan[i].y = 2.0f;
      small_scan[i].z = 1.0f;
    }
    auto fb = odom.processScan(0.05, small_scan, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);
    EXPECT_TRUE(std::isfinite(odom.state().pose.position.x));

    // 2. Duplicate / zero-dt IMU timestamps during calibration
    for (int i = 0; i < 60; ++i) {
      dlio::ImuSample s;
      s.timestamp = (i < 5) ? 0.01 : (0.01 + i * 0.005);
      s.linear_acceleration = {0.0f, 0.0f, 9.80665f};
      auto st = odom.processImu(s);
      EXPECT_TRUE(std::isfinite(st.pose.position.x));
      EXPECT_TRUE(std::isfinite(st.pose.orientation.w));
    }
    EXPECT_TRUE(odom.state().imu_calibrated);

    // 3. Nullptr and empty scans
    fb = odom.processScan(0.35, nullptr, 0, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);
    std::vector<dlio::LidarPoint> empty_scan;
    fb = odom.processScan(0.36, empty_scan, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);

    // 4. All-NaN / Inf scan
    std::vector<dlio::LidarPoint> nan_scan(200);
    for (auto & pt : nan_scan) {
      pt.x = std::numeric_limits<float>::quiet_NaN();
      pt.y = std::numeric_limits<float>::infinity();
      pt.z = -std::numeric_limits<float>::infinity();
    }
    fb = odom.processScan(0.37, nan_scan, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);

    // 5. All points inside crop_size box (should all be filtered out safely)
    std::vector<dlio::LidarPoint> cropped_scan(200);
    for (auto & pt : cropped_scan) {
      pt.x = 0.2f;
      pt.y = -0.2f;
      pt.z = 0.1f;
    }
    fb = odom.processScan(0.38, cropped_scan, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);

    // 6. Sparse scan below gicp_min_num_points
    fb = odom.processScan(0.39, small_scan, dlio::LidarSensorType::Ouster);
    EXPECT_FALSE(fb.converged);
    EXPECT_TRUE(std::isfinite(odom.state().pose.position.x));
  }
}

TEST(DlioLibraryTest, NonIdentityExtrinsicsRecoverBaseTrajectory)
{
  const auto seq = generatePureCppSequence(7, 4500, 0.3);

  // Mount LiDAR rotated +90 deg around Z and translated (0.3, -0.1, 0.25) in base_link:
  // p_base = R_b2l * p_lidar + t_b2l  =>  p_lidar = R_b2l^T * (p_base - t_b2l)
  // For +90 deg yaw: R_b2l = [[0, -1, 0], [1, 0, 0], [0, 0, 1]]
  //                  R_b2l^T = [[0, 1, 0], [-1, 0, 0], [0, 0, 1]]
  const float tx = 0.3f, ty = -0.1f, tz = 0.25f;
  const float half_angle = static_cast<float>(M_PI * 0.25);  // 45 deg => 90 deg rotation

  dlio::Extrinsics ext;
  ext.base_to_lidar.translation = {tx, ty, tz};
  ext.base_to_lidar.rotation = {std::cos(half_angle), 0.0f, 0.0f, std::sin(half_angle)};

  dlio::OdometryConfig cpu_cfg;
  cpu_cfg.backend = dlio::BackendType::CpuOpenMP;
  cpu_cfg.imu_calib_time = 0.3;
  cpu_cfg.num_threads = 4;
  cpu_cfg.extrinsics = ext;

  dlio::OdometryConfig auto_cfg = cpu_cfg;
  auto_cfg.backend = dlio::BackendType::Auto;

  dlio::Odometry odom_cpu(cpu_cfg);
  dlio::Odometry odom_auto(auto_cfg);

  std::size_t imu_idx = 0;
  for (const auto & s : seq.scans) {
    while (imu_idx < seq.imu.size() && seq.imu[imu_idx].timestamp <= s.first + 0.1) {
      odom_cpu.processImu(seq.imu[imu_idx]);
      odom_auto.processImu(seq.imu[imu_idx]);
      imu_idx++;
    }

    // Transform scan points from base_link frame into the mounted LiDAR frame
    std::vector<dlio::LidarPoint> lidar_scan = s.second;
    for (auto & pt : lidar_scan) {
      const float bx = pt.x - tx;
      const float by = pt.y - ty;
      const float bz = pt.z - tz;
      pt.x = by;
      pt.y = -bx;
      pt.z = bz;
    }

    EXPECT_TRUE(odom_cpu.processScan(s.first, lidar_scan, dlio::LidarSensorType::Ouster).converged);
    EXPECT_TRUE(
      odom_auto.processScan(s.first, lidar_scan, dlio::LidarSensorType::Ouster).converged);
  }

  // Forward motion along +X should be recovered in base_link frame (not rotated into +Y)
  const auto p_cpu = odom_cpu.state().pose.position;
  const auto p_auto = odom_auto.state().pose.position;
  const auto lp_cpu = odom_cpu.lidarPose().position;
  EXPECT_GT(p_cpu.x, 0.25f) << "p_cpu=(" << p_cpu.x << "," << p_cpu.y << "," << p_cpu.z
                            << ") lp_cpu=(" << lp_cpu.x << "," << lp_cpu.y << "," << lp_cpu.z
                            << ") kf=" << odom_cpu.numKeyframes();
  EXPECT_GT(p_auto.x, 0.25f) << "p_auto=(" << p_auto.x << "," << p_auto.y << "," << p_auto.z << ")";
  EXPECT_LT(vecDist(p_cpu, p_auto), 0.15f);
}

TEST(DlioLibraryTest, PostResetSecondRunMatchesFirstRun)
{
  const auto seq = generatePureCppSequence(6, 4000, 0.3);

  dlio::OdometryConfig cfg;
  cfg.backend = dlio::BackendType::Auto;
  cfg.imu_calib_time = 0.3;
  cfg.num_threads = 4;

  dlio::Odometry odom(cfg);

  auto run_once = [&]() -> dlio::Vec3 {
    std::size_t imu_idx = 0;
    for (const auto & s : seq.scans) {
      while (imu_idx < seq.imu.size() && seq.imu[imu_idx].timestamp <= s.first + 0.1) {
        odom.processImu(seq.imu[imu_idx++]);
      }
      EXPECT_TRUE(odom.processScan(s.first, s.second, dlio::LidarSensorType::Ouster).converged);
    }
    return odom.state().pose.position;
  };

  const auto pos_first = run_once();
  const auto kf_first = odom.numKeyframes();
  ASSERT_GT(kf_first, 0u);

  odom.reset();
  EXPECT_EQ(odom.numKeyframes(), 0u);
  EXPECT_FALSE(odom.state().initialized);

  const auto pos_second = run_once();
  EXPECT_EQ(odom.numKeyframes(), kf_first);
  EXPECT_LT(vecDist(pos_first, pos_second), 0.05f);
}

TEST(DlioLibraryTest, BackendFallbackAndMoveSemantics)
{
  // Invalid GPU index with fallback enabled -> cleanly selects CpuOpenMP
  dlio::OdometryConfig fb_cfg;
  fb_cfg.backend = dlio::BackendType::OneApiGpu;
  fb_cfg.gpu_device_index = 99;
  fb_cfg.allow_cpu_fallback = true;

  dlio::Odometry odom_fallback(fb_cfg);
  EXPECT_EQ(odom_fallback.activeBackend(), dlio::BackendType::CpuOpenMP);

  // Invalid GPU index with fallback disabled -> throws std::runtime_error
  dlio::OdometryConfig strict_cfg = fb_cfg;
  strict_cfg.allow_cpu_fallback = false;
  EXPECT_THROW((void)dlio::Odometry(strict_cfg), std::runtime_error);

  // Move construction & move assignment
  dlio::Odometry moved_ctor(std::move(odom_fallback));
  EXPECT_EQ(moved_ctor.activeBackend(), dlio::BackendType::CpuOpenMP);

  dlio::Odometry moved_assign(fb_cfg);
  moved_assign = std::move(moved_ctor);
  EXPECT_EQ(moved_assign.activeBackend(), dlio::BackendType::CpuOpenMP);
}

TEST(DlioLibraryTest, GicpCorrectsImuPriorDrift)
{
  // Deliberately inject an uncalibrated +1.2 m/s^2 IMU acceleration bias in X on a
  // stationary sensor. Without GICP correction (e.g. if submap covariances become NaN
  // and T_corr collapses to Identity), open-loop IMU integration drifts ~0.30 m in 0.7 s.
  // With working GICP + submap covariances, both CPU and GPU must hold position near 0.
  auto seq = generatePureCppSequence(7, 4500, 0.3);
  // Keep sensor stationary (use scan 0's geometry for all scans) while IMU has +1.2 m/s^2 X bias
  const auto stationary_scan = seq.scans.front().second;
  for (auto & s : seq.scans) {
    s.second = stationary_scan;
  }
  for (auto & m : seq.imu) {
    m.linear_acceleration = {1.2f, 0.0f, 9.80665f};
    m.angular_velocity = {0.0f, 0.0f, 0.0f};
  }

  for (const auto backend : {dlio::BackendType::CpuOpenMP, dlio::BackendType::Auto}) {
    dlio::OdometryConfig cfg;
    cfg.backend = backend;
    cfg.imu_calibrate = false;
    cfg.num_threads = 4;

    dlio::Odometry odom(cfg);
    std::size_t imu_idx = 0;
    for (const auto & s : seq.scans) {
      while (imu_idx < seq.imu.size() && seq.imu[imu_idx].timestamp <= s.first + 0.1) {
        odom.processImu(seq.imu[imu_idx++]);
      }
      auto fb = odom.processScan(s.first, s.second, dlio::LidarSensorType::Ouster);
      EXPECT_TRUE(fb.converged);
    }

    const auto p = odom.state().pose.position;
    const float err = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    EXPECT_LT(err, 0.08f) << "GICP failed to hold stationary pose against IMU bias on "
                          << odom.activeDeviceName() << " (p=[" << p.x << "," << p.y << "," << p.z
                          << "])";
  }
}

TEST(DlioLibraryTest, SurvivesMultiSecondSensorGap)
{
  // Simulate a 10-second gap in IMU and LiDAR streams (e.g. cold GPU SYCL JIT pause
  // or sensor dropout) on a stationary sensor with small residual accelerometer noise.
  // Without dt clamping in processImu() and updateState(), a single 10 s step explodes
  // position/velocity via 0.5*a*dt^2 and dt*geo_Kp >> 2.
  auto seq = generatePureCppSequence(6, 4500, 0.3);
  const auto stationary_scan = seq.scans.front().second;

  for (const auto backend : {dlio::BackendType::CpuOpenMP, dlio::BackendType::Auto}) {
    dlio::OdometryConfig cfg;
    cfg.backend = backend;
    cfg.imu_calibrate = false;
    cfg.num_threads = 4;

    dlio::Odometry odom(cfg);

    // Feed 0.4 s of normal 200 Hz IMU and 2 scans
    for (int k = 0; k <= 80; ++k) {
      dlio::ImuSample m;
      m.timestamp = 1.0 + k * 0.005;
      m.linear_acceleration = {0.1f, -0.05f, 9.80665f};
      m.angular_velocity = {0.0f, 0.0f, 0.0f};
      odom.processImu(m);
    }
    EXPECT_TRUE(odom.processScan(1.10, stationary_scan, dlio::LidarSensorType::Unknown).converged);
    EXPECT_TRUE(odom.processScan(1.20, stationary_scan, dlio::LidarSensorType::Unknown).converged);

    // Jump timestamps forward by 10.0 seconds with a slight accel step (triggers
    // integrateImu across the gap when the next scan arrives before the IMU recovers)
    dlio::ImuSample post_gap;
    post_gap.timestamp = 11.20;
    post_gap.linear_acceleration = {0.25f, -0.10f, 9.80665f};
    post_gap.angular_velocity = {0.01f, 0.0f, 0.0f};
    odom.processImu(post_gap);
    EXPECT_TRUE(odom.processScan(10.80, stationary_scan, dlio::LidarSensorType::Unknown).converged);

    for (int k = 1; k <= 60; ++k) {
      dlio::ImuSample m;
      m.timestamp = 11.20 + k * 0.005;
      m.linear_acceleration = {0.1f, -0.05f, 9.80665f};
      m.angular_velocity = {0.0f, 0.0f, 0.0f};
      odom.processImu(m);
    }
    EXPECT_TRUE(odom.processScan(11.30, stationary_scan, dlio::LidarSensorType::Unknown).converged);
    EXPECT_TRUE(odom.processScan(11.40, stationary_scan, dlio::LidarSensorType::Unknown).converged);

    const auto p = odom.state().pose.position;
    EXPECT_TRUE(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
    const float err = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    EXPECT_LT(err, 0.25f) << "Pose diverged after 10 s sensor gap on " << odom.activeDeviceName()
                          << " (p=[" << p.x << "," << p.y << "," << p.z << "])";
  }
}

}  // namespace
