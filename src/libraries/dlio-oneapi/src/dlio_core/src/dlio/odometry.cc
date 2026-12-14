/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Direct LiDAR-Inertial Odometry (DLIO) — Pimpl Facade    *
 *                                                         *
 ***********************************************************/

#include "dlio/odometry.hpp"

#include <cmath>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "dlio/odom_cpu.h"

#ifdef DLIO_WITH_ONEAPI
#include <sycl/sycl.hpp>
#include "dlio/oneapi/odom_oneapi.h"
#endif

namespace dlio
{

namespace
{

SensorType toInternalSensor(LidarSensorType sensor)
{
  switch (sensor) {
    case LidarSensorType::Ouster:
      return SensorType::OUSTER;
    case LidarSensorType::Velodyne:
      return SensorType::VELODYNE;
    case LidarSensorType::Hesai:
      return SensorType::HESAI;
    case LidarSensorType::Livox:
      return SensorType::LIVOX;
    case LidarSensorType::Unknown:
    default:
      return SensorType::UNKNOWN;
  }
}

OdometryParams toInternalParams(const OdometryConfig & cfg)
{
  OdometryParams p;
  p.num_threads = cfg.num_threads;
  p.verbose = cfg.verbose;
  p.deskew = cfg.deskew;
  p.gravity = cfg.gravity;
  p.time_offset = cfg.time_offset;
  p.adaptive_params = cfg.adaptive_params;

  p.obs_submap_thresh = cfg.obs_submap_thresh;
  p.obs_keyframe_thresh = cfg.obs_keyframe_thresh;
  p.obs_keyframe_lag = cfg.obs_keyframe_lag;

  p.keyframe_thresh_dist = cfg.keyframe_thresh_dist;
  p.keyframe_thresh_rot = cfg.keyframe_thresh_rot;

  p.submap_knn = cfg.submap_knn;
  p.submap_kcv = cfg.submap_kcv;
  p.submap_kcc = cfg.submap_kcc;
  p.submap_concave_alpha = cfg.submap_concave_alpha;

  p.densemap_filtered = cfg.densemap_filtered;
  p.wait_until_move = cfg.wait_until_move;

  p.crop_size = cfg.crop_size;
  p.vf_use = cfg.vf_use;
  p.vf_res = cfg.vf_res;

  p.imu_calibrate = cfg.imu_calibrate;
  p.calibrate_gyro = cfg.calibrate_gyro;
  p.calibrate_accel = cfg.calibrate_accel;
  p.gravity_align = cfg.gravity_align;
  p.imu_calib_time = cfg.imu_calib_time;
  p.imu_buffer_size = cfg.imu_buffer_size;

  p.gicp_min_num_points = cfg.gicp_min_num_points;
  p.gicp_k_correspondences = cfg.gicp_k_correspondences;
  p.gicp_max_corr_dist = cfg.gicp_max_corr_dist;
  p.gicp_max_iter = cfg.gicp_max_iter;
  p.gicp_transformation_ep = cfg.gicp_transformation_ep;
  p.gicp_rotation_ep = cfg.gicp_rotation_ep;
  p.gicp_init_lambda_factor = cfg.gicp_init_lambda_factor;

  p.geo_Kp = cfg.geo_Kp;
  p.geo_Kv = cfg.geo_Kv;
  p.geo_Kq = cfg.geo_Kq;
  p.geo_Kab = cfg.geo_Kab;
  p.geo_Kgb = cfg.geo_Kgb;
  p.geo_abias_max = cfg.geo_abias_max;
  p.geo_gbias_max = cfg.geo_gbias_max;

  p.record_history = cfg.record_trajectory;
  return p;
}

Vec3 fromEigenVec(const Eigen::Vector3f & v) { return Vec3{v.x(), v.y(), v.z()}; }

Quat fromEigenQuat(const Eigen::Quaternionf & q) { return Quat{q.w(), q.x(), q.y(), q.z()}; }

Eigen::Matrix3f toRotationMatrix(const Quat & q_in)
{
  Eigen::Quaternionf q(q_in.w, q_in.x, q_in.y, q_in.z);
  const float norm = q.norm();
  if (norm < 1e-6f || !std::isfinite(norm)) {
    return Eigen::Matrix3f::Identity();
  }
  q.normalize();
  return q.toRotationMatrix();
}

Eigen::Vector3f toEigenVec(const Vec3 & v) { return Eigen::Vector3f(v.x, v.y, v.z); }

template <typename OdomEngineT>
OdometryState extractState(const OdomEngineT & engine)
{
  const auto & s = engine.getState();
  const auto & lp = engine.getLidarPose();

  OdometryState out;
  out.timestamp = engine.getLastTimestamp();
  out.pose.position = fromEigenVec(s.p);
  out.pose.orientation = fromEigenQuat(s.q);
  out.lidar_pose.position = fromEigenVec(lp.p);
  out.lidar_pose.orientation = fromEigenQuat(lp.q);
  out.linear_velocity_world = fromEigenVec(s.v.lin.w);
  out.linear_velocity_body = fromEigenVec(s.v.lin.b);
  out.angular_velocity_body = fromEigenVec(s.v.ang.b);
  out.gyro_bias = fromEigenVec(s.b.gyro);
  out.accel_bias = fromEigenVec(s.b.accel);
  out.initialized = engine.isInitialized();
  out.imu_calibrated = engine.isImuCalibrated();
  return out;
}

FrameTelemetry toFrameTelemetry(const FrameBreakdown & fb, bool keyframe_added)
{
  FrameTelemetry t;
  t.preprocess_ms = fb.preprocess_ms;
  t.deskew_ms = fb.deskew_ms;
  t.voxel_ms = fb.voxel_ms;
  t.source_cov_ms = fb.source_cov_ms;
  t.gicp_align_ms = fb.gicp_align_ms;
  t.keyframe_submap_ms = fb.keyframe_submap_ms;
  t.geo_observer_ms = fb.geo_observer_ms;
  t.total_frame_ms = fb.total_frame_ms;
  t.raw_points = fb.raw_points;
  t.filtered_points = fb.filtered_points;
  t.submap_points = fb.submap_points;
  t.num_keyframes = fb.num_keyframes;
  t.converged = fb.converged;
  t.keyframe_added = keyframe_added;
  return t;
}

std::vector<LidarPoint> fromInternalCloud(const pcl::PointCloud<PointType>::ConstPtr & cloud)
{
  std::vector<LidarPoint> out;
  if (!cloud || cloud->empty()) {
    return out;
  }
  out.resize(cloud->points.size());
  for (std::size_t i = 0; i < cloud->points.size(); ++i) {
    const auto & src = cloud->points[i];
    auto & dst = out[i];
    dst.x = src.x;
    dst.y = src.y;
    dst.z = src.z;
    dst.intensity = src.intensity;
    dst.timestamp = src.timestamp;
    dst.time_offset_s = src.time;
    dst.t_ns = src.t;
  }
  return out;
}

#ifdef DLIO_WITH_ONEAPI
struct SyclCandidate
{
  DeviceInfo info;
  sycl::device device;
};

std::vector<SyclCandidate> discoverSyclDevices()
{
  std::vector<SyclCandidate> candidates;
  try {
    const auto platforms = sycl::platform::get_platforms();
    int gpu_idx = 0;
    int cpu_idx = 0;

    // First pass: collect Level Zero GPUs and OpenCL CPUs
    for (const auto & platform : platforms) {
      const auto backend = platform.get_backend();
      for (const auto & dev : platform.get_devices()) {
        if (dev.is_gpu()) {
          if (backend == sycl::backend::opencl) {
            continue;  // Prefer Level Zero for Intel GPUs
          }
          SyclCandidate c;
          c.info.id = (gpu_idx == 0) ? "oneapi_gpu" : ("oneapi_gpu_" + std::to_string(gpu_idx));
          c.info.name = dev.get_info<sycl::info::device::name>();
          c.info.backend = BackendType::OneApiGpu;
          c.info.is_gpu = true;
          c.info.is_cpu = false;
          c.info.device_index = gpu_idx;
          c.device = dev;
          candidates.push_back(std::move(c));
          gpu_idx++;
        } else if (dev.is_cpu() && cpu_idx == 0) {
          SyclCandidate c;
          c.info.id = "oneapi_cpu";
          c.info.name = dev.get_info<sycl::info::device::name>();
          c.info.backend = BackendType::OneApiCpu;
          c.info.is_gpu = false;
          c.info.is_cpu = true;
          c.info.device_index = 0;
          c.device = dev;
          candidates.push_back(std::move(c));
          cpu_idx++;
        }
      }
    }
  } catch (...) {
    // Gracefully ignore runtime/driver absence and allow CPU fallback.
  }
  return candidates;
}
#endif

}  // namespace

struct Odometry::Impl
{
  mutable std::mutex mtx;
  OdometryConfig config;
  BackendType active_backend{BackendType::CpuOpenMP};
  std::string active_device_name{"CPU OpenMP"};

  std::unique_ptr<OdomCPU> cpu_engine;
#ifdef DLIO_WITH_ONEAPI
  std::unique_ptr<sycl::queue> sycl_queue;
  std::unique_ptr<oneapi::OdomOneAPI> oneapi_engine;
#endif

  // Reusable host conversion buffer to avoid per-scan allocation churn
  pcl::PointCloud<PointType>::Ptr scan_buffer;

  explicit Impl(const OdometryConfig & cfg) : config(cfg)
  {
    scan_buffer = pcl::make_shared<pcl::PointCloud<PointType>>();
    const OdometryParams params = toInternalParams(cfg);

    bool initialized_oneapi = false;

#ifdef DLIO_WITH_ONEAPI
    if (cfg.backend != BackendType::CpuOpenMP) {
      const auto sycl_devs = discoverSyclDevices();

      auto trySelectGpu = [&](int index) -> bool {
        for (const auto & c : sycl_devs) {
          if (c.info.backend == BackendType::OneApiGpu && c.info.device_index == index) {
            sycl_queue = std::make_unique<sycl::queue>(c.device);
            oneapi_engine = std::make_unique<oneapi::OdomOneAPI>(params, sycl_queue.get());
            active_backend = BackendType::OneApiGpu;
            active_device_name = c.info.name;
            return true;
          }
        }
        return false;
      };

      auto trySelectCpu = [&]() -> bool {
        for (const auto & c : sycl_devs) {
          if (c.info.backend == BackendType::OneApiCpu) {
            sycl_queue = std::make_unique<sycl::queue>(c.device);
            oneapi_engine = std::make_unique<oneapi::OdomOneAPI>(params, sycl_queue.get());
            active_backend = BackendType::OneApiCpu;
            active_device_name = c.info.name;
            return true;
          }
        }
        return false;
      };

      try {
        if (cfg.backend == BackendType::Auto) {
          initialized_oneapi =
            trySelectGpu(cfg.gpu_device_index) || trySelectGpu(0) || trySelectCpu();
        } else if (cfg.backend == BackendType::OneApiGpu) {
          initialized_oneapi = trySelectGpu(cfg.gpu_device_index);
        } else if (cfg.backend == BackendType::OneApiCpu) {
          initialized_oneapi = trySelectCpu();
        }
      } catch (...) {
        sycl_queue.reset();
        oneapi_engine.reset();
        initialized_oneapi = false;
      }

      if (!initialized_oneapi && !cfg.allow_cpu_fallback) {
        throw std::runtime_error(
          "dlio::Odometry: requested oneAPI backend is unavailable and allow_cpu_fallback=false");
      }
    }
#else
    if (
      cfg.backend != BackendType::CpuOpenMP && cfg.backend != BackendType::Auto &&
      !cfg.allow_cpu_fallback) {
      throw std::runtime_error(
        "dlio::Odometry: built without Intel oneAPI SYCL support and allow_cpu_fallback=false");
    }
#endif

    if (!initialized_oneapi) {
      cpu_engine = std::make_unique<OdomCPU>(params);
      active_backend = BackendType::CpuOpenMP;
      active_device_name = "CPU OpenMP";
    }

    applyExtrinsics(cfg.extrinsics);
  }

  void applyExtrinsics(const Extrinsics & ext)
  {
    const Eigen::Vector3f t_imu = toEigenVec(ext.base_to_imu.translation);
    const Eigen::Matrix3f R_imu = toRotationMatrix(ext.base_to_imu.rotation);
    const Eigen::Vector3f t_lidar = toEigenVec(ext.base_to_lidar.translation);
    const Eigen::Matrix3f R_lidar = toRotationMatrix(ext.base_to_lidar.rotation);

#ifdef DLIO_WITH_ONEAPI
    if (oneapi_engine) {
      oneapi_engine->setExtrinsics(t_imu, R_imu, t_lidar, R_lidar);
      return;
    }
#endif
    if (cpu_engine) {
      cpu_engine->setExtrinsics(t_imu, R_imu, t_lidar, R_lidar);
    }
  }
};

Odometry::Odometry(const OdometryConfig & config) : impl_(std::make_unique<Impl>(config)) {}

Odometry::~Odometry() = default;

Odometry::Odometry(Odometry &&) noexcept = default;
Odometry & Odometry::operator=(Odometry &&) noexcept = default;

std::vector<DeviceInfo> Odometry::availableDevices()
{
  std::vector<DeviceInfo> out;
#ifdef DLIO_WITH_ONEAPI
  for (const auto & c : discoverSyclDevices()) {
    out.push_back(c.info);
  }
#endif
  DeviceInfo cpu;
  cpu.id = "cpu_openmp";
  cpu.name = "CPU OpenMP";
  cpu.backend = BackendType::CpuOpenMP;
  cpu.is_gpu = false;
  cpu.is_cpu = true;
  cpu.device_index = 0;
  out.push_back(std::move(cpu));
  return out;
}

bool Odometry::hasOneApiSupport()
{
#ifdef DLIO_WITH_ONEAPI
  return true;
#else
  return false;
#endif
}

BackendType Odometry::activeBackend() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
  return impl_->active_backend;
}

std::string Odometry::activeDeviceName() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
  return impl_->active_device_name;
}

void Odometry::reset()
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    impl_->oneapi_engine->reset();
    impl_->applyExtrinsics(impl_->config.extrinsics);
    return;
  }
#endif
  if (impl_->cpu_engine) {
    impl_->cpu_engine->reset();
    impl_->applyExtrinsics(impl_->config.extrinsics);
  }
}

void Odometry::setExtrinsics(const Extrinsics & extrinsics)
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
  impl_->config.extrinsics = extrinsics;
  impl_->applyExtrinsics(extrinsics);
}

void Odometry::setNumThreads(int num_threads)
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
  impl_->config.num_threads = num_threads;
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    impl_->oneapi_engine->setNumThreads(num_threads);
    return;
  }
#endif
  if (impl_->cpu_engine) {
    impl_->cpu_engine->setNumThreads(num_threads);
  }
}

OdometryState Odometry::processImu(const ImuSample & sample)
{
  std::lock_guard<std::mutex> lock(impl_->mtx);

  ImuMeasurement meas;
  meas.stamp = sample.timestamp;
  meas.ang_vel = toEigenVec(sample.angular_velocity);
  meas.lin_accel = toEigenVec(sample.linear_acceleration);

#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    impl_->oneapi_engine->processImu(meas);
    return extractState(*impl_->oneapi_engine);
  }
#endif
  impl_->cpu_engine->processImu(meas);
  return extractState(*impl_->cpu_engine);
}

FrameTelemetry Odometry::processScan(
  double header_timestamp, const LidarPoint * points, std::size_t num_points,
  LidarSensorType sensor)
{
  std::lock_guard<std::mutex> lock(impl_->mtx);

  auto & cloud = impl_->scan_buffer;
  cloud->points.resize(points ? num_points : 0);
  if (points && num_points > 0) {
    for (std::size_t i = 0; i < num_points; ++i) {
      const auto & src = points[i];
      auto & dst = cloud->points[i];
      dst.x = src.x;
      dst.y = src.y;
      dst.z = src.z;
      dst.intensity = src.intensity;
      dst.t = src.t_ns;
      dst.time = src.time_offset_s;
      dst.timestamp = src.timestamp;
    }
  }
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;
  cloud->is_dense = false;

  const SensorType internal_sensor = toInternalSensor(sensor);

#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    const std::size_t prev_kf = impl_->oneapi_engine->getNumKeyframes();
    const FrameBreakdown fb =
      impl_->oneapi_engine->processScan(header_timestamp, cloud, internal_sensor);
    const bool kf_added = impl_->oneapi_engine->getNumKeyframes() > prev_kf;
    return toFrameTelemetry(fb, kf_added);
  }
#endif

  const std::size_t prev_kf = impl_->cpu_engine->getNumKeyframes();
  const FrameBreakdown fb =
    impl_->cpu_engine->processScan(header_timestamp, cloud, internal_sensor);
  const bool kf_added = impl_->cpu_engine->getNumKeyframes() > prev_kf;
  return toFrameTelemetry(fb, kf_added);
}

FrameTelemetry Odometry::processScan(
  double header_timestamp, const std::vector<LidarPoint> & points, LidarSensorType sensor)
{
  return processScan(header_timestamp, points.data(), points.size(), sensor);
}

OdometryState Odometry::state() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    return extractState(*impl_->oneapi_engine);
  }
#endif
  return extractState(*impl_->cpu_engine);
}

Pose Odometry::lidarPose() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    const auto & lp = impl_->oneapi_engine->getLidarPose();
    return Pose{fromEigenVec(lp.p), fromEigenQuat(lp.q)};
  }
#endif
  const auto & lp = impl_->cpu_engine->getLidarPose();
  return Pose{fromEigenVec(lp.p), fromEigenQuat(lp.q)};
}

std::size_t Odometry::numKeyframes() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    return impl_->oneapi_engine->getNumKeyframes();
  }
#endif
  return impl_->cpu_engine->getNumKeyframes();
}

std::vector<LidarPoint> Odometry::getDeskewedScan() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    return fromInternalCloud(impl_->oneapi_engine->getCurrentScan());
  }
#endif
  return fromInternalCloud(impl_->cpu_engine->getCurrentScan());
}

std::vector<LidarPoint> Odometry::getSubmapPoints() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    return fromInternalCloud(impl_->oneapi_engine->getSubmapCloud());
  }
#endif
  return fromInternalCloud(impl_->cpu_engine->getSubmapCloud());
}

std::vector<Pose> Odometry::trajectory() const
{
  std::lock_guard<std::mutex> lock(impl_->mtx);
  std::vector<Pose> out;
#ifdef DLIO_WITH_ONEAPI
  if (impl_->oneapi_engine) {
    const auto & traj = impl_->oneapi_engine->getTrajectory();
    out.reserve(traj.size());
    for (const auto & entry : traj) {
      out.push_back(Pose{fromEigenVec(entry.first), fromEigenQuat(entry.second)});
    }
    return out;
  }
#endif
  const auto & traj = impl_->cpu_engine->getTrajectory();
  out.reserve(traj.size());
  for (const auto & entry : traj) {
    out.push_back(Pose{fromEigenVec(entry.first), fromEigenQuat(entry.second)});
  }
  return out;
}

}  // namespace dlio
