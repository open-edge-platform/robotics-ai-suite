/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * DLIO Comparative Benchmark Harness & Trajectory Gen     *
 *                                                         *
 ***********************************************************/

#pragma once

#include <sycl/sycl.hpp>
#include <tbb/global_control.h>

#ifdef _OPENMP
#include <omp.h>
#endif

#ifdef __linux__
#include <sched.h>
#include <time.h>
#endif

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "dlio/dlio.h"

namespace dlio
{
namespace benchmarks
{

inline int detectHardwareThreads()
{
  const unsigned int hc = std::thread::hardware_concurrency();
  if (hc > 0) {
    return static_cast<int>(hc);
  }
#ifdef _OPENMP
  const int omp_procs = omp_get_num_procs();
  if (omp_procs > 0) {
    return omp_procs;
  }
#endif
  return 8;
}

// ---------------------------------------------------------------------------
// 0. Host CPU Thread Budget Guard (OpenMP + oneTBB + Linux Core Affinity)
// ---------------------------------------------------------------------------

inline double readProcessCpuTimeMs()
{
#ifdef __linux__
  struct timespec ts{};
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) {
    return static_cast<double>(ts.tv_sec) * 1000.0 + static_cast<double>(ts.tv_nsec) * 1e-6;
  }
#endif
  return 0.0;
}

class ThreadBudgetGuard
{
public:
  explicit ThreadBudgetGuard(int max_threads, bool pin_cores = false)
  : max_threads_(max_threads), pin_cores_(pin_cores)
  {
    if (max_threads_ <= 0) {
      return;
    }
#ifdef _OPENMP
    prev_omp_threads_ = omp_get_max_threads();
    omp_set_num_threads(max_threads_);
#endif
    tbb_limit_ = std::make_unique<tbb::global_control>(
      tbb::global_control::max_allowed_parallelism, static_cast<std::size_t>(max_threads_));

#ifdef __linux__
    if (pin_cores_) {
      if (sched_getaffinity(0, sizeof(cpu_set_t), &prev_mask_) == 0) {
        has_prev_mask_ = true;
        cpu_set_t mask;
        CPU_ZERO(&mask);
        int assigned = 0;
        for (int c = 0; c < CPU_SETSIZE && assigned < max_threads_; ++c) {
          if (CPU_ISSET(c, &prev_mask_)) {
            CPU_SET(c, &mask);
            assigned++;
          }
        }
        if (assigned > 0) {
          sched_setaffinity(0, sizeof(cpu_set_t), &mask);
        }
      }
    }
#endif
  }

  ~ThreadBudgetGuard()
  {
#ifdef __linux__
    if (has_prev_mask_) {
      sched_setaffinity(0, sizeof(cpu_set_t), &prev_mask_);
    }
#endif
#ifdef _OPENMP
    if (prev_omp_threads_ > 0) {
      omp_set_num_threads(prev_omp_threads_);
    }
#endif
  }

  ThreadBudgetGuard(const ThreadBudgetGuard &) = delete;
  ThreadBudgetGuard & operator=(const ThreadBudgetGuard &) = delete;

private:
  int max_threads_{0};
  bool pin_cores_{false};
  int prev_omp_threads_{0};
  std::unique_ptr<tbb::global_control> tbb_limit_;
#ifdef __linux__
  cpu_set_t prev_mask_{};
  bool has_prev_mask_{false};
#endif
};

// ---------------------------------------------------------------------------
// 1. SYCL Device Discovery & Queue Abstraction
// ---------------------------------------------------------------------------

struct DeviceTarget
{
  std::string name;         // e.g. "oneapi_gpu", "oneapi_gpu_1", "oneapi_cpu"
  std::string device_name;  // Full hardware name
  bool is_gpu{false};
  bool is_cpu{false};
  sycl::device device;
  std::unique_ptr<sycl::queue> queue;
};

inline std::vector<DeviceTarget> getAvailableDevices()
{
  std::vector<DeviceTarget> targets;
  const auto platforms = sycl::platform::get_platforms();

  std::size_t gpu_idx = 0;
  std::size_t cpu_idx = 0;

  for (const auto & platform : platforms) {
    const auto backend = platform.get_backend();
    const auto devices = platform.get_devices();
    for (const auto & dev : devices) {
      if (dev.is_gpu()) {
        if (backend == sycl::backend::opencl) {
          continue;  // Prefer Level Zero for Intel GPUs
        }
        DeviceTarget target;
        target.name = (gpu_idx == 0) ? "oneapi_gpu" : ("oneapi_gpu_" + std::to_string(gpu_idx));
        target.device_name = dev.get_info<sycl::info::device::name>();
        target.is_gpu = true;
        target.device = dev;
        target.queue = std::make_unique<sycl::queue>(dev);
        targets.push_back(std::move(target));
        gpu_idx++;
      } else if (dev.is_cpu() && cpu_idx == 0) {
        DeviceTarget target;
        target.name = "oneapi_cpu";
        target.device_name = dev.get_info<sycl::info::device::name>();
        target.is_cpu = true;
        target.device = dev;
        target.queue = std::make_unique<sycl::queue>(dev);
        targets.push_back(std::move(target));
        cpu_idx++;
      }
    }
  }
  return targets;
}

// ---------------------------------------------------------------------------
// 2. Deterministic Structured 3D Environment & LiDAR-Inertial Sequence Gen
// ---------------------------------------------------------------------------

struct GroundTruthPose
{
  double stamp{0.0};
  Eigen::Vector3f p{Eigen::Vector3f::Zero()};
  Eigen::Quaternionf q{Eigen::Quaternionf::Identity()};
  Eigen::Vector3f v_world{Eigen::Vector3f::Zero()};
  Eigen::Vector3f a_world{Eigen::Vector3f::Zero()};
  Eigen::Vector3f omega_body{Eigen::Vector3f::Zero()};
};

struct LidarInertialSequence
{
  std::vector<ImuMeasurement> imu_samples;
  std::vector<std::pair<double, pcl::PointCloud<PointType>::Ptr>> scans;
  std::vector<GroundTruthPose> ground_truth;
};

// Analytical smooth 3D trajectory (figure-8 / corridor flight)
inline GroundTruthPose evaluateTrajectory(double t, double t_calib = 3.0)
{
  GroundTruthPose gt;
  gt.stamp = t;

  if (t <= t_calib) {
    return gt;
  }

  const double tau = t - t_calib;
  const double vx = 1.5;  // 1.5 m/s forward motion after ramp
  const double wy = 0.6;  // lateral sinusoid frequency
  const double ay = 1.2;  // lateral amplitude
  const double wz = 0.4;
  const double az = 0.3;

  // Use a smooth C2 ramp for forward motion so v(0) = 0, a(0) = 0
  // x(tau) = vx * (tau - (1/wx)*sin(wx*tau)) for tau < pi/wx, then constant velocity vx
  const double wx = 2.0;
  double px = 0.0, v_x = 0.0, a_x = 0.0;
  const double ramp_t = M_PI / wx;
  if (tau < ramp_t) {
    px = 0.5 * vx * (tau - std::sin(wx * tau) / wx);
    v_x = 0.5 * vx * (1.0 - std::cos(wx * tau));
    a_x = 0.5 * vx * wx * std::sin(wx * tau);
  } else {
    px = 0.5 * vx * ramp_t + vx * (tau - ramp_t);
    v_x = vx;
    a_x = 0.0;
  }

  const double py = ay * (1.0 - std::cos(wy * tau));
  const double pz = az * (1.0 - std::cos(wz * tau));

  const double v_y = ay * wy * std::sin(wy * tau);
  const double v_z = az * wz * std::sin(wz * tau);

  const double a_y = ay * wy * wy * std::cos(wy * tau);
  const double a_z = az * wz * wz * std::cos(wz * tau);

  const double yaw = 0.15 * (1.0 - std::cos(0.5 * tau));
  const double yaw_rate = 0.15 * 0.5 * std::sin(0.5 * tau);

  gt.p = Eigen::Vector3f(static_cast<float>(px), static_cast<float>(py), static_cast<float>(pz));
  gt.v_world =
    Eigen::Vector3f(static_cast<float>(v_x), static_cast<float>(v_y), static_cast<float>(v_z));
  gt.a_world =
    Eigen::Vector3f(static_cast<float>(a_x), static_cast<float>(a_y), static_cast<float>(a_z));
  gt.q = Eigen::Quaternionf(Eigen::AngleAxisf(static_cast<float>(yaw), Eigen::Vector3f::UnitZ()));
  gt.omega_body = Eigen::Vector3f(0.0f, 0.0f, static_cast<float>(yaw_rate));
  return gt;
}

// Generate a dense, structured 3D architectural environment (floor, walls, pillars, boxes).
// For point counts > 48k, spatial extent scales as sqrt(N / 40k) to preserve realistic LiDAR
// surface density (~0.15m spacing) across 64-beam, 128-beam, and dual-LiDAR sweeps.
inline pcl::PointCloud<PointType>::Ptr generateStructuredWorldMap(
  std::size_t num_points = 40000, std::uint32_t seed = 42)
{
  auto world = pcl::make_shared<pcl::PointCloud<PointType>>();
  world->points.reserve(num_points);

  std::mt19937 gen(seed);
  std::uniform_real_distribution<float> noise(-0.005f, 0.005f);

  const float scale =
    (num_points > 48000) ? std::sqrt(static_cast<float>(num_points) / 40000.0f) : 1.0f;
  const float x_min = -8.0f * scale;
  const float x_span = 36.0f * scale;
  const float y_half = 6.0f * scale;
  const float z_span = 4.5f * std::min(scale, 2.5f);

  // Use deterministic grid sampling across 3 orthogonal surface families (floor, corridor walls,
  // and cross-baffles) so every point has a well-conditioned local neighborhood (20-NN radius < 0.4m).
  const std::size_t n_floor = num_points / 3;
  const std::size_t n_walls = num_points / 3;
  const std::size_t n_baffles = num_points - n_floor - n_walls;

  // 1. Floor grid
  std::size_t floor_nx = static_cast<std::size_t>(std::sqrt(n_floor * 3.0));
  std::size_t floor_ny = std::max<std::size_t>(1, n_floor / std::max<std::size_t>(1, floor_nx));
  for (std::size_t i = 0; i < n_floor; ++i) {
    std::size_t ix = i % floor_nx;
    std::size_t iy = (i / floor_nx) % floor_ny;
    PointType pt;
    pt.x = x_min + x_span * (static_cast<float>(ix) / static_cast<float>(floor_nx)) + noise(gen);
    pt.y = -y_half + (2.0f * y_half) * (static_cast<float>(iy) / static_cast<float>(floor_ny)) +
           noise(gen);
    pt.z = -1.5f + noise(gen);
    pt.intensity = 100.0f;
    pt.t = 0;
    world->points.push_back(pt);
  }

  // 2. Left & Right Corridor Walls
  std::size_t wall_half = std::max<std::size_t>(1, n_walls / 2);
  std::size_t wall_nx = static_cast<std::size_t>(std::sqrt(wall_half * 8.0));
  std::size_t wall_nz = std::max<std::size_t>(1, wall_half / std::max<std::size_t>(1, wall_nx));
  for (std::size_t i = 0; i < n_walls; ++i) {
    bool right_wall = (i >= wall_half);
    std::size_t idx = right_wall ? (i - wall_half) : i;
    std::size_t ix = idx % wall_nx;
    std::size_t iz = (idx / wall_nx) % wall_nz;
    PointType pt;
    pt.x = x_min + x_span * (static_cast<float>(ix) / static_cast<float>(wall_nx)) + noise(gen);
    pt.y = (right_wall ? y_half : -y_half) + noise(gen);
    pt.z = -1.5f + z_span * (static_cast<float>(iz) / static_cast<float>(wall_nz)) + noise(gen);
    pt.intensity = 100.0f;
    pt.t = 0;
    world->points.push_back(pt);
  }

  // 3. Transverse Baffles / Pillars
  const int num_baffles = std::max(6, static_cast<int>(std::round(6.0f * scale)));
  std::size_t pts_per_baffle = std::max<std::size_t>(1, n_baffles / num_baffles);
  std::size_t b_ny = static_cast<std::size_t>(std::sqrt(pts_per_baffle * 2.0));
  std::size_t b_nz = std::max<std::size_t>(1, pts_per_baffle / std::max<std::size_t>(1, b_ny));
  const float baffle_step = x_span / static_cast<float>(num_baffles);
  for (std::size_t i = 0; i < n_baffles; ++i) {
    int b_id = static_cast<int>(i % num_baffles);
    std::size_t idx = i / num_baffles;
    std::size_t iy = idx % b_ny;
    std::size_t iz = (idx / b_ny) % b_nz;
    float bx = (x_min + 0.5f * baffle_step) + baffle_step * static_cast<float>(b_id);
    // Leave middle corridor open (-2 to 2) by placing baffles on sides [-y_half, -2] and [2, y_half]
    float side_span = std::max(4.0f, y_half - 2.0f);
    float u = static_cast<float>(iy) / static_cast<float>(b_ny);
    float py =
      (u < 0.5f) ? (-y_half + 2.0f * side_span * u) : (2.0f + 2.0f * side_span * (u - 0.5f));
    PointType pt;
    pt.x = bx + noise(gen);
    pt.y = py + noise(gen);
    pt.z = -1.5f + z_span * (static_cast<float>(iz) / static_cast<float>(b_nz)) + noise(gen);
    pt.intensity = 100.0f;
    pt.t = 0;
    world->points.push_back(pt);
  }

  world->width = static_cast<std::uint32_t>(world->points.size());
  world->height = 1;
  world->is_dense = true;
  return world;
}

inline LidarInertialSequence generateSyntheticSequence(
  int num_scans = 20, std::size_t points_per_scan = 12000, double lidar_hz = 10.0,
  double imu_hz = 400.0, double calib_time = 0.5)
{
  LidarInertialSequence seq;
  auto world = generateStructuredWorldMap(std::max<std::size_t>(points_per_scan * 3, 36000), 42);

  const double scan_dt = 1.0 / lidar_hz;
  const double imu_dt = 1.0 / imu_hz;
  const double total_time = calib_time + (num_scans + 4) * scan_dt;
  const float gravity = 9.80665f;

  // 1. Generate high-rate IMU stream
  // Start stationary for [0, calib_time + 0.15] so calibration finishes and at least 0.15s
  // of calibrated IMU samples precede the first scan.
  const double motion_start = calib_time + 0.15;
  for (double t = 0.0; t <= total_time; t += imu_dt) {
    GroundTruthPose gt = evaluateTrajectory(t, motion_start);
    ImuMeasurement imu;
    imu.stamp = t;
    imu.ang_vel = gt.omega_body;
    Eigen::Vector3f a_grav_world = gt.a_world + Eigen::Vector3f(0.f, 0.f, gravity);
    imu.lin_accel = gt.q.conjugate()._transformVector(a_grav_world);
    seq.imu_samples.push_back(imu);
  }

  // 2. Generate LiDAR scans with intra-sweep motion distortion (Ouster timestamp format)
  const int num_azimuth_slices = 64;
  for (int s = 0; s < num_scans; ++s) {
    const double sweep_start = motion_start + s * scan_dt;
    GroundTruthPose gt_mid = evaluateTrajectory(sweep_start + 0.5 * scan_dt, motion_start);
    seq.ground_truth.push_back(gt_mid);

    auto scan = pcl::make_shared<pcl::PointCloud<PointType>>();
    scan->points.resize(points_per_scan);
    scan->width = static_cast<std::uint32_t>(points_per_scan);
    scan->height = 1;
    scan->is_dense = true;

    for (std::size_t i = 0; i < points_per_scan; ++i) {
      const int slice = static_cast<int>((i * num_azimuth_slices) / points_per_scan);
      const double rel_sec = (static_cast<double>(slice) / num_azimuth_slices) * (scan_dt * 0.9);
      const double pt_time = sweep_start + rel_sec;

      GroundTruthPose gt_pt = evaluateTrajectory(pt_time, motion_start);
      // Sample evenly across floor, walls, and baffles in every azimuth slice
      std::size_t group = i % 3;
      std::size_t group_offset =
        (group == 0) ? 0
                     : (group == 1 ? (world->points.size() / 3) : (2 * world->points.size() / 3));
      std::size_t group_size = world->points.size() / 3;
      const auto & w_pt = world->points[group_offset + ((i / 3) * 7) % group_size];
      Eigen::Vector3f p_w(w_pt.x, w_pt.y, w_pt.z);
      Eigen::Vector3f p_body = gt_pt.q.conjugate()._transformVector(p_w - gt_pt.p);

      // Keep points outside the 1m ego crop box
      if (p_body.norm() < 1.5f) {
        p_body.x() += 4.0f;
      }

      PointType pt;
      pt.x = p_body.x();
      pt.y = p_body.y();
      pt.z = p_body.z();
      pt.intensity = w_pt.intensity;
      pt.t = static_cast<std::uint32_t>(rel_sec * 1e9);
      scan->points[i] = pt;
    }

    seq.scans.emplace_back(sweep_start, scan);
  }

  return seq;
}

}  // namespace benchmarks
}  // namespace dlio
