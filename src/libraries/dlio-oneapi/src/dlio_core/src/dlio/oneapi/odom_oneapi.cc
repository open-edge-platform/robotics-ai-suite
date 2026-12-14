/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: MIT                            *
 *                                                         *
 * Derived from Direct LiDAR-Inertial Odometry (DLIO)      *
 * Copyright (c) 2022 VECTR Lab, UCLA                      *
 *                                                         *
 * Intel oneAPI / SYCL Accelerated DLIO Odometry           *
 *                                                         *
 ***********************************************************/

#include "dlio/oneapi/odom_oneapi.h"

#include <unordered_map>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace dlio
{
namespace oneapi
{

OdomOneAPI::OdomOneAPI(const OdometryParams & params, sycl::queue * queue)
: params_(params), queue_(queue)
{
  reset();
}

void OdomOneAPI::setQueue(sycl::queue & queue)
{
  if (queue_ != &queue) {
    d_deskew_pts_.release();
    d_deskew_fidx_.release();
    d_deskew_tfs_.release();
    d_voxel_out_.clear();
    d_deskew_n_ = 0;
    deskew_on_device_ = false;
    current_scan_on_device_ = false;
  }
  queue_ = &queue;
  voxel_oneapi_.setQueue(queue);
  gicp_.setQueue(queue);
  gicp_temp_.setQueue(queue);
}

sycl::queue & OdomOneAPI::getQueue() const
{
  return queue_ ? *queue_ : pcl::oneapi::getDefaultQueue();
}

void OdomOneAPI::setNumThreads(int n)
{
  params_.num_threads = n;
  gicp_.setNumThreads(n);
  gicp_temp_.setNumThreads(n);
}

void OdomOneAPI::setExtrinsics(
  const Eigen::Vector3f & t_base_to_imu, const Eigen::Matrix3f & R_base_to_imu,
  const Eigen::Vector3f & t_base_to_lidar, const Eigen::Matrix3f & R_base_to_lidar)
{
  extrinsics_.baselink2imu.t = t_base_to_imu;
  extrinsics_.baselink2imu.R = R_base_to_imu;
  extrinsics_.baselink2imu_T = Eigen::Matrix4f::Identity();
  extrinsics_.baselink2imu_T.block<3, 3>(0, 0) = R_base_to_imu;
  extrinsics_.baselink2imu_T.block<3, 1>(0, 3) = t_base_to_imu;

  extrinsics_.baselink2lidar.t = t_base_to_lidar;
  extrinsics_.baselink2lidar.R = R_base_to_lidar;
  extrinsics_.baselink2lidar_T = Eigen::Matrix4f::Identity();
  extrinsics_.baselink2lidar_T.block<3, 3>(0, 0) = R_base_to_lidar;
  extrinsics_.baselink2lidar_T.block<3, 1>(0, 3) = t_base_to_lidar;
}

pcl::PointCloud<PointType>::ConstPtr OdomOneAPI::getCurrentScan()
{
  ensureCurrentScanHost();
  return current_scan_;
}

void OdomOneAPI::reset()
{
  dlio_initialized_ = false;
  first_valid_scan_ = false;
  first_imu_received_ = false;
  imu_calibrated_ = !params_.imu_calibrate;
  submap_hasChanged_ = true;
  gicp_hasConverged_ = false;
  deskew_status_ = false;
  deskew_size_ = 0;

  calib_samples_ = 0;
  gyro_avg_.setZero();
  accel_avg_.setZero();
  prev_transform_imu_stamp_ = 0.0;
  ang_vel_cg_prev_.setZero();
  median_spaciousness_prev_ = 0.0f;
  density_prev_ = 0.0f;

  T_ = Eigen::Matrix4f::Identity();
  T_prior_ = Eigen::Matrix4f::Identity();
  T_corr_ = Eigen::Matrix4f::Identity();

  state_ = State{};
  lidarPose_ = Pose{};
  imuPose_ = Pose{};
  geo_.first_opt_done = false;
  geo_.prev_p.setZero();
  geo_.prev_q.setIdentity();
  geo_.prev_vel.setZero();

  imu_buffer_.set_capacity(params_.imu_buffer_size);
  imu_buffer_.clear();
  imu_meas_ = ImuMeas{};
  first_imu_stamp_set_ = false;
  first_imu_stamp_ = 0.0;
  prev_imu_stamp_ = 0.0;

  original_scan_.reset();
  deskewed_scan_.reset();
  current_scan_.reset();
  deskew_on_device_ = false;
  current_scan_on_device_ = false;
  d_deskew_n_ = 0;

  scan_header_stamp_ = 0.0;
  scan_stamp_ = 0.0;
  prev_scan_stamp_ = 0.0;
  first_scan_stamp_ = 0.0;
  elapsed_time_ = 0.0;

  keyframes_.clear();
  keyframe_timestamps_.clear();
  keyframe_normals_.clear();
  keyframe_transformations_.clear();
  num_processed_keyframes_ = 0;

  submap_cloud_ = pcl::make_shared<pcl::PointCloud<PointType>>();
  submap_normals_.reset();
  submap_kdtree_.reset();
  submap_kf_idx_curr_.clear();
  submap_kf_idx_prev_.clear();
  keyframe_convex_.clear();
  keyframe_concave_.clear();

  trajectory_.clear();
  breakdowns_.clear();
  metrics_.spaciousness.clear();
  metrics_.density.clear();
  metrics_.spaciousness.push_back(0.0f);
  metrics_.density.push_back(static_cast<float>(params_.gicp_max_corr_dist));

#if DLIO_HAS_QHULL
  convex_hull_.setDimension(3);
  concave_hull_.setDimension(3);
  concave_hull_.setAlpha(params_.keyframe_thresh_dist);
  concave_hull_.setKeepInformation(true);
#endif

  sycl::queue & q = getQueue();
  gicp_.clearSource();
  gicp_.clearTarget();
  gicp_.source_density_ = 0.0f;
  gicp_.target_density_ = 0.0f;
  gicp_.setQueue(q);
  gicp_.setNumThreads(params_.num_threads);
  gicp_.setCorrespondenceRandomness(params_.gicp_k_correspondences);
  gicp_.setMaxCorrespondenceDistance(params_.gicp_max_corr_dist);
  gicp_.setMaximumIterations(params_.gicp_max_iter);
  gicp_.setTransformationEpsilon(params_.gicp_transformation_ep);
  gicp_.setRotationEpsilon(params_.gicp_rotation_ep);
  gicp_.setInitialLambdaFactor(params_.gicp_init_lambda_factor);

  gicp_temp_.clearSource();
  gicp_temp_.clearTarget();
  gicp_temp_.source_density_ = 0.0f;
  gicp_temp_.target_density_ = 0.0f;
  gicp_temp_.setQueue(q);
  gicp_temp_.setNumThreads(params_.num_threads);
  gicp_temp_.setCorrespondenceRandomness(params_.gicp_k_correspondences);
  gicp_temp_.setMaxCorrespondenceDistance(params_.gicp_max_corr_dist);
  gicp_temp_.setMaximumIterations(params_.gicp_max_iter);
  gicp_temp_.setTransformationEpsilon(params_.gicp_transformation_ep);
  gicp_temp_.setRotationEpsilon(params_.gicp_rotation_ep);
  gicp_temp_.setInitialLambdaFactor(params_.gicp_init_lambda_factor);

  crop_.setNegative(true);
  crop_.setMin(Eigen::Vector4f(-params_.crop_size, -params_.crop_size, -params_.crop_size, 1.0f));
  crop_.setMax(Eigen::Vector4f(params_.crop_size, params_.crop_size, params_.crop_size, 1.0f));

  voxel_oneapi_.setQueue(q);
  voxel_oneapi_.setLeafSize(
    static_cast<float>(params_.vf_res), static_cast<float>(params_.vf_res),
    static_cast<float>(params_.vf_res));

  // Pre-warm GPU SYCL kernels (VoxelGrid + NanoGICP) once per device before live
  // sensor callbacks arrive so cold SPIR-V JIT does not stall the first real-time scan.
  if (q.get_device().is_gpu()) {
    static std::mutex warmup_mtx;
    static std::set<std::string> warmed_devices;
    const std::string dev_key = q.get_device().get_info<sycl::info::device::name>();
    bool need_warmup = false;
    {
      std::lock_guard<std::mutex> lk(warmup_mtx);
      need_warmup = warmed_devices.insert(dev_key).second;
    }
    if (need_warmup) {
      auto dummy_xyz = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
      auto dummy_pt = pcl::make_shared<pcl::PointCloud<PointType>>();
      dummy_xyz->points.reserve(128);
      dummy_pt->points.reserve(128);
      for (int i = 0; i < 128; ++i) {
        const float x = 1.0f + 0.5f * static_cast<float>(i % 8);
        const float y = 1.0f + 0.5f * static_cast<float>((i / 8) % 8);
        const float z = 0.5f * static_cast<float>(i / 64);
        dummy_xyz->points.emplace_back(x, y, z);
        PointType pt;
        pt.x = x;
        pt.y = y;
        pt.z = z;
        pt.intensity = 1.0f;
        pt.t = 0;
        dummy_pt->points.push_back(pt);
      }
      dummy_xyz->width = static_cast<uint32_t>(dummy_xyz->points.size());
      dummy_xyz->height = 1;
      dummy_xyz->is_dense = true;
      dummy_pt->width = static_cast<uint32_t>(dummy_pt->points.size());
      dummy_pt->height = 1;
      dummy_pt->is_dense = true;

      pcl::PointCloud<pcl::PointXYZ> filtered_xyz;
      voxel_oneapi_.setInputCloud(dummy_xyz);
      voxel_oneapi_.filter(filtered_xyz);

      gicp_.setInputSource(dummy_pt);
      gicp_.calculateSourceCovariances();
      gicp_.setInputTarget(dummy_pt);
      gicp_.calculateTargetCovariances();
      pcl::PointCloud<PointType> aligned;
      gicp_.align(aligned);
      gicp_.clearSource();
      gicp_.clearTarget();
      gicp_.source_density_ = 0.0f;
      gicp_.target_density_ = 0.0f;
    }
  }
}

ImuMeasurement OdomOneAPI::transformImu(const ImuMeasurement & imu_raw)
{
  ImuMeasurement imu = imu_raw;
  double dt = imu.stamp - prev_transform_imu_stamp_;
  prev_transform_imu_stamp_ = imu.stamp;
  if (dt <= 0.0 || dt > 0.1) {
    dt = 1.0 / 200.0;
  }

  Eigen::Vector3f ang_vel_cg = extrinsics_.baselink2imu.R * imu_raw.ang_vel;
  Eigen::Vector3f lin_accel_cg = extrinsics_.baselink2imu.R * imu_raw.lin_accel;
  lin_accel_cg =
    lin_accel_cg +
    ((ang_vel_cg - ang_vel_cg_prev_) / static_cast<float>(dt)).cross(-extrinsics_.baselink2imu.t) +
    ang_vel_cg.cross(ang_vel_cg.cross(-extrinsics_.baselink2imu.t));
  ang_vel_cg_prev_ = ang_vel_cg;

  imu.ang_vel = ang_vel_cg;
  imu.lin_accel = lin_accel_cg;
  return imu;
}

void OdomOneAPI::processImu(const ImuMeasurement & imu_raw)
{
  first_imu_received_ = true;
  ImuMeasurement imu = transformImu(imu_raw);

  if (!first_imu_stamp_set_) {
    first_imu_stamp_ = imu.stamp;
    first_imu_stamp_set_ = true;
  }

  if (!imu_calibrated_) {
    if ((imu.stamp - first_imu_stamp_) < params_.imu_calib_time) {
      calib_samples_++;
      gyro_avg_ += imu.ang_vel;
      accel_avg_ += imu.lin_accel;
    } else {
      if (calib_samples_ > 0) {
        gyro_avg_ /= static_cast<float>(calib_samples_);
        accel_avg_ /= static_cast<float>(calib_samples_);
      }

      Eigen::Vector3f grav_vec(0.f, 0.f, static_cast<float>(params_.gravity));

      if (params_.gravity_align) {
        Eigen::Vector3f accel_diff = accel_avg_ - state_.b.accel;
        if (accel_diff.norm() > 1e-3f) {
          grav_vec = accel_diff.normalized() * static_cast<float>(std::abs(params_.gravity));
          Eigen::Quaternionf grav_q = Eigen::Quaternionf::FromTwoVectors(
            grav_vec, Eigen::Vector3f(0.f, 0.f, static_cast<float>(params_.gravity)));
          grav_q.normalize();
          state_.q = grav_q;
          T_.block<3, 3>(0, 0) = state_.q.toRotationMatrix();
          lidarPose_.q = state_.q;
        }
      }
      if (params_.calibrate_accel) {
        state_.b.accel = accel_avg_ - grav_vec;
      }
      if (params_.calibrate_gyro) {
        state_.b.gyro = gyro_avg_;
      }
      imu_calibrated_ = true;
      prev_imu_stamp_ = imu.stamp;
    }
  } else {
    double dt = imu.stamp - prev_imu_stamp_;
    if (dt <= 0.0 || dt > 0.1) {
      dt = 1.0 / 200.0;
    }
    imu_meas_.stamp = imu.stamp;
    imu_meas_.dt = dt;
    prev_imu_stamp_ = imu_meas_.stamp;

    imu_meas_.lin_accel = (imu_accel_sm_ * imu.lin_accel) - state_.b.accel;
    imu_meas_.ang_vel = imu.ang_vel - state_.b.gyro;

    imu_buffer_.push_front(imu_meas_);

    if (geo_.first_opt_done) {
      propagateState();
    }
  }
}

void OdomOneAPI::getScanInput(
  double header_stamp, const pcl::PointCloud<PointType>::ConstPtr & raw_scan, SensorType sensor)
{
  auto original_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
  original_scan->points.reserve(raw_scan->points.size());

  const float min_c = -static_cast<float>(params_.crop_size);
  const float max_c = static_cast<float>(params_.crop_size);

  for (const auto & pt : raw_scan->points) {
    if (!std::isfinite(pt.x) || !std::isfinite(pt.y) || !std::isfinite(pt.z)) {
      continue;
    }
    if (
      pt.x >= min_c && pt.x <= max_c && pt.y >= min_c && pt.y <= max_c && pt.z >= min_c &&
      pt.z <= max_c) {
      continue;
    }
    original_scan->points.push_back(pt);
  }
  original_scan->width = static_cast<std::uint32_t>(original_scan->points.size());
  original_scan->height = 1;
  original_scan->is_dense = true;

  sensor_ = sensor;
  if (sensor_ == SensorType::UNKNOWN) {
    params_.deskew = false;
  }

  scan_header_stamp_ = header_stamp;
  original_scan_ = original_scan;
}

void OdomOneAPI::preprocessPoints(double & deskew_ms, double & voxel_ms)
{
  deskew_on_device_ = false;
  current_scan_on_device_ = false;
  d_deskew_n_ = 0;
  auto t0 = std::chrono::steady_clock::now();
  if (params_.deskew) {
    deskewPointcloud();
    if (!first_valid_scan_) {
      deskew_ms = 0.0;
      voxel_ms = 0.0;
      return;
    }
  } else {
    scan_stamp_ = scan_header_stamp_;
    if (!first_valid_scan_) {
      if (imu_buffer_.empty() || scan_stamp_ <= imu_buffer_.back().stamp) {
        return;
      }
      first_valid_scan_ = true;
      T_prior_ = T_;
    } else {
      auto frames =
        integrateImu(prev_scan_stamp_, lidarPose_.q, lidarPose_.p, geo_.prev_vel, {scan_stamp_});
      if (!frames.empty()) {
        T_prior_ = frames.back();
      } else {
        T_prior_ = T_;
      }
    }
    auto deskewed_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
    pcl::transformPointCloud(
      *original_scan_, *deskewed_scan, T_prior_ * extrinsics_.baselink2lidar_T);
    deskewed_scan_ = deskewed_scan;
    deskew_status_ = false;
  }
  auto t1 = std::chrono::steady_clock::now();
  deskew_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

  // VoxelGrid Downsampling via libpcl-oneapi (`pcl::oneapi::VoxelGrid` strided USM / async API)
  auto t2 = std::chrono::steady_clock::now();
  if (params_.vf_use && (deskew_on_device_ || (deskewed_scan_ && !deskewed_scan_->empty()))) {
    sycl::queue & q = getQueue();
    voxel_oneapi_.setQueue(q);

    if (deskew_on_device_ && d_deskew_n_ > 0) {
      voxel_event_ = voxel_oneapi_.filterAsync(
        reinterpret_cast<const float *>(d_deskew_pts_.ptr()), d_deskew_n_, d_voxel_out_,
        sizeof(sycl::float4), {deskew_event_});
      voxel_event_.wait_and_throw();
    } else {
      const std::size_t n = deskewed_scan_->size();
      std::vector<sycl::float4> host_pts(n);
      for (std::size_t i = 0; i < n; ++i) {
        host_pts[i] = sycl::float4(
          (*deskewed_scan_)[i].x, (*deskewed_scan_)[i].y, (*deskewed_scan_)[i].z, 1.0f);
      }
      if (d_deskew_pts_.size() < n) {
        d_deskew_pts_.create(n, &q);
      }
      d_deskew_pts_.upload(host_pts.data(), n);
      voxel_event_ = voxel_oneapi_.filterAsync(
        reinterpret_cast<const float *>(d_deskew_pts_.ptr()), n, d_voxel_out_,
        sizeof(sycl::float4));
      voxel_event_.wait_and_throw();
    }

    // Keep voxelized cloud strictly device-resident; only download to host if a keyframe is added
    current_scan_.reset();
    current_scan_on_device_ = true;
  } else {
    current_scan_ = deskewed_scan_;
    current_scan_on_device_ = false;
  }
  auto t3 = std::chrono::steady_clock::now();
  voxel_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
}

void OdomOneAPI::ensureCurrentScanHost()
{
  if (current_scan_ || !current_scan_on_device_) {
    return;
  }
  pcl::PointCloud<pcl::PointXYZ> xyz_out;
  d_voxel_out_.download(xyz_out);

  auto current_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
  current_scan->width = xyz_out.width;
  current_scan->height = xyz_out.height;
  current_scan->is_dense = true;
  current_scan->points.resize(xyz_out.size());
  for (std::size_t i = 0; i < xyz_out.size(); ++i) {
    current_scan->points[i].x = xyz_out.points[i].x;
    current_scan->points[i].y = xyz_out.points[i].y;
    current_scan->points[i].z = xyz_out.points[i].z;
  }
  current_scan_ = current_scan;
}

void OdomOneAPI::deskewPointcloud()
{
  const std::size_t n_pts = original_scan_->points.size();
  if (n_pts == 0) {
    return;
  }

  const double sweep_ref_time = scan_header_stamp_;
  auto extract_time_direct = [&](const PointType & pt) -> double {
    if (sensor_ == SensorType::OUSTER) return sweep_ref_time + pt.t * 1e-9;
    if (sensor_ == SensorType::VELODYNE) return sweep_ref_time + pt.time;
    if (sensor_ == SensorType::HESAI) return pt.timestamp;
    return pt.timestamp * 1e-9;
  };

  // O(N) unique-timestamp bucketing without sorting 48-byte PointType structs on the host
  std::vector<double> raw_unique_ts;
  raw_unique_ts.reserve(1024);
  std::unordered_map<double, int> ts_to_raw_id;
  ts_to_raw_id.reserve(1024);
  std::vector<int> pt_raw_id(n_pts);

  double last_t = 0.0;
  int last_id = -1;
  for (std::size_t i = 0; i < n_pts; ++i) {
    const double t = extract_time_direct(original_scan_->points[i]);
    if (i > 0 && t == last_t) {
      pt_raw_id[i] = last_id;
      continue;
    }
    auto it = ts_to_raw_id.find(t);
    if (it == ts_to_raw_id.end()) {
      const int id = static_cast<int>(raw_unique_ts.size());
      raw_unique_ts.push_back(t);
      ts_to_raw_id.emplace(t, id);
      last_id = id;
    } else {
      last_id = it->second;
    }
    last_t = t;
    pt_raw_id[i] = last_id;
  }

  const std::size_t n_ts = raw_unique_ts.size();
  std::vector<int> sort_order(n_ts);
  std::iota(sort_order.begin(), sort_order.end(), 0);
  std::sort(sort_order.begin(), sort_order.end(), [&](int a, int b) {
    return raw_unique_ts[a] < raw_unique_ts[b];
  });

  std::vector<double> timestamps(n_ts);
  std::vector<int> raw_to_sorted(n_ts);
  const double offset =
    (params_.time_offset && sensor_ != SensorType::OUSTER && sensor_ != SensorType::VELODYNE)
      ? (sweep_ref_time - raw_unique_ts[sort_order.front()])
      : 0.0;
  for (std::size_t s = 0; s < n_ts; ++s) {
    timestamps[s] = raw_unique_ts[sort_order[s]] + offset;
    raw_to_sorted[sort_order[s]] = static_cast<int>(s);
  }

  const int median_pt_index = static_cast<int>(n_ts / 2);
  scan_stamp_ = timestamps[median_pt_index];

  if (!first_valid_scan_) {
    if (imu_buffer_.empty() || scan_stamp_ <= imu_buffer_.back().stamp) {
      return;
    }
    first_valid_scan_ = true;
    T_prior_ = T_;
    const Eigen::Matrix4f tf = T_prior_ * extrinsics_.baselink2lidar_T;
    auto deskewed_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
    deskewed_scan->points = original_scan_->points;
    deskewed_scan->width = static_cast<std::uint32_t>(n_pts);
    deskewed_scan->height = 1;
    deskewed_scan->is_dense = true;
    for (auto & pt : deskewed_scan->points) {
      pt.getVector4fMap()[3] = 1.0f;
      pt.getVector4fMap() = tf * pt.getVector4fMap();
    }
    deskewed_scan_ = deskewed_scan;
    deskew_status_ = true;
    return;
  }

  auto frames =
    integrateImu(prev_scan_stamp_, lidarPose_.q, lidarPose_.p, geo_.prev_vel, timestamps);
  deskew_size_ = static_cast<int>(frames.size());

  if (frames.size() != timestamps.size()) {
    T_prior_ = T_;
    const Eigen::Matrix4f tf = T_prior_ * extrinsics_.baselink2lidar_T;
    auto deskewed_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
    deskewed_scan->points = original_scan_->points;
    deskewed_scan->width = static_cast<std::uint32_t>(n_pts);
    deskewed_scan->height = 1;
    deskewed_scan->is_dense = true;
    for (auto & pt : deskewed_scan->points) {
      pt.getVector4fMap()[3] = 1.0f;
      pt.getVector4fMap() = tf * pt.getVector4fMap();
    }
    deskewed_scan_ = deskewed_scan;
    deskew_status_ = false;
    return;
  }

  T_prior_ = frames[median_pt_index];

  // SYCL-accelerated continuous-time deskewing kernel over compact 16-byte float4 points
  sycl::queue & q = getQueue();

  std::vector<sycl::float4> host_pts(n_pts);
  std::vector<int> pt_frame_idx(n_pts);
  for (std::size_t i = 0; i < n_pts; ++i) {
    const auto & p = original_scan_->points[i];
    host_pts[i] = sycl::float4(p.x, p.y, p.z, 1.0f);
    pt_frame_idx[i] = raw_to_sorted[pt_raw_id[i]];
  }

  std::vector<float> flat_transforms(n_ts * 12);
  for (std::size_t i = 0; i < n_ts; ++i) {
    const Eigen::Matrix4f T = frames[i] * extrinsics_.baselink2lidar_T;
    float * tf = flat_transforms.data() + i * 12;
    tf[0] = T(0, 0);
    tf[1] = T(0, 1);
    tf[2] = T(0, 2);
    tf[3] = T(0, 3);
    tf[4] = T(1, 0);
    tf[5] = T(1, 1);
    tf[6] = T(1, 2);
    tf[7] = T(1, 3);
    tf[8] = T(2, 0);
    tf[9] = T(2, 1);
    tf[10] = T(2, 2);
    tf[11] = T(2, 3);
  }

  if (d_deskew_pts_.size() < n_pts) {
    d_deskew_pts_.create(n_pts, &q);
  }
  d_deskew_pts_.upload(host_pts.data(), n_pts);
  if (d_deskew_fidx_.size() < n_pts) {
    d_deskew_fidx_.create(n_pts, &q);
  }
  d_deskew_fidx_.upload(pt_frame_idx.data(), n_pts);
  if (d_deskew_tfs_.size() < n_ts * 12) {
    d_deskew_tfs_.create(n_ts * 12, &q);
  }
  d_deskew_tfs_.upload(flat_transforms.data(), n_ts * 12);

  sycl::float4 * pts_ptr = d_deskew_pts_.ptr();
  const int * fidx_ptr = d_deskew_fidx_.ptr();
  const float * tfs_ptr = d_deskew_tfs_.ptr();

  deskew_event_ = q.submit([&](sycl::handler & h) {
    h.parallel_for(sycl::range<1>(n_pts), [=](sycl::id<1> item) {
      const std::size_t idx = item[0];
      const int fi = fidx_ptr[idx];
      const float * tf = tfs_ptr + fi * 12;
      const sycl::float4 p = pts_ptr[idx];
      const float x = p.x(), y = p.y(), z = p.z();
      pts_ptr[idx] = sycl::float4(
        tf[0] * x + tf[1] * y + tf[2] * z + tf[3], tf[4] * x + tf[5] * y + tf[6] * z + tf[7],
        tf[8] * x + tf[9] * y + tf[10] * z + tf[11], 1.0f);
    });
  });

  if (params_.vf_use) {
    d_deskew_n_ = n_pts;
    deskew_on_device_ = true;
    deskewed_scan_.reset();
  } else {
    deskew_event_.wait_and_throw();
    d_deskew_pts_.download(host_pts.data());
    auto deskewed_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
    deskewed_scan->points.resize(n_pts);
    deskewed_scan->width = static_cast<std::uint32_t>(n_pts);
    deskewed_scan->height = 1;
    deskewed_scan->is_dense = true;
    for (std::size_t i = 0; i < n_pts; ++i) {
      deskewed_scan->points[i].x = host_pts[i].x();
      deskewed_scan->points[i].y = host_pts[i].y();
      deskewed_scan->points[i].z = host_pts[i].z();
    }
    deskewed_scan_ = deskewed_scan;
  }
  deskew_status_ = true;
}

void OdomOneAPI::initializeInputTarget()
{
  ensureCurrentScanHost();
  prev_scan_stamp_ = scan_stamp_;
  keyframes_.push_back(std::make_pair(std::make_pair(lidarPose_.p, lidarPose_.q), current_scan_));
  keyframe_timestamps_.push_back(scan_header_stamp_);
  keyframe_normals_.push_back(gicp_.getSourceCovariances());
  keyframe_transformations_.push_back(T_corr_);
}

void OdomOneAPI::setInputSource()
{
  gicp_.clearSource();
  if (current_scan_on_device_) {
    gicp_.setInputSourceDevice(d_voxel_out_, voxel_event_);
    gicp_.calculateSourceCovariancesDevice();
  } else {
    gicp_.setInputSource(current_scan_);
    gicp_.calculateSourceCovariances();
  }
}

void OdomOneAPI::initializeDLIO()
{
  if (!first_imu_received_ || !imu_calibrated_) {
    return;
  }
  dlio_initialized_ = true;
}

FrameBreakdown OdomOneAPI::processScan(
  double header_stamp, const pcl::PointCloud<PointType>::ConstPtr & raw_scan, SensorType sensor)
{
  FrameBreakdown fb{};
  fb.raw_points = raw_scan ? raw_scan->size() : 0;

  auto frame_start = std::chrono::steady_clock::now();

  if (first_scan_stamp_ == 0.0) {
    first_scan_stamp_ = header_stamp;
  }

  if (!dlio_initialized_) {
    initializeDLIO();
  }

  auto prep_start = std::chrono::steady_clock::now();
  getScanInput(header_stamp, raw_scan, sensor);
  preprocessPoints(fb.deskew_ms, fb.voxel_ms);
  auto prep_end = std::chrono::steady_clock::now();
  fb.preprocess_ms = std::chrono::duration<double, std::milli>(prep_end - prep_start).count();

  const std::size_t filtered_pts =
    current_scan_on_device_ ? d_voxel_out_.size() : (current_scan_ ? current_scan_->size() : 0);
  if (!first_valid_scan_ || static_cast<int>(filtered_pts) <= params_.gicp_min_num_points) {
    fb.total_frame_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start)
        .count();
    return fb;
  }

  fb.filtered_points = filtered_pts;

  computeMetrics();
  if (params_.adaptive_params) {
    setAdaptiveParams();
  }

  auto cov_start = std::chrono::steady_clock::now();
  setInputSource();
  auto cov_end = std::chrono::steady_clock::now();
  fb.source_cov_ms = std::chrono::duration<double, std::milli>(cov_end - cov_start).count();

  if (keyframes_.empty()) {
    auto kf_start = std::chrono::steady_clock::now();
    initializeInputTarget();
    buildKeyframesAndSubmap(state_);
    auto kf_end = std::chrono::steady_clock::now();
    fb.keyframe_submap_ms = std::chrono::duration<double, std::milli>(kf_end - kf_start).count();
    fb.submap_points = submap_cloud_ ? submap_cloud_->size() : 0;
    fb.num_keyframes = keyframes_.size();
    fb.converged = true;
    geo_.first_opt_done = true;
    if (params_.record_history) {
      trajectory_.push_back(std::make_pair(state_.p, state_.q));
    }
    fb.total_frame_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start)
        .count();
    if (params_.record_history) {
      breakdowns_.push_back(fb);
    }
    return fb;
  }

  getNextPose(fb.gicp_align_ms, fb.geo_observer_ms);

  auto kf_start = std::chrono::steady_clock::now();
  updateKeyframes();
  buildKeyframesAndSubmap(state_);
  auto kf_end = std::chrono::steady_clock::now();
  fb.keyframe_submap_ms = std::chrono::duration<double, std::milli>(kf_end - kf_start).count();

  if (params_.record_history) {
    trajectory_.push_back(std::make_pair(state_.p, state_.q));
  }
  prev_scan_stamp_ = scan_stamp_;
  elapsed_time_ = scan_stamp_ - first_scan_stamp_;

  gicp_hasConverged_ = gicp_.hasConverged();
  geo_.first_opt_done = true;

  fb.submap_points = submap_cloud_ ? submap_cloud_->size() : 0;
  fb.num_keyframes = keyframes_.size();
  fb.converged = gicp_hasConverged_;
  fb.total_frame_ms =
    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start)
      .count();
  if (params_.record_history) {
    breakdowns_.push_back(fb);
  }
  return fb;
}

void OdomOneAPI::getNextPose(double & align_ms, double & geo_ms)
{
  auto t0 = std::chrono::steady_clock::now();
  if (submap_hasChanged_) {
    gicp_.clearTarget();
    gicp_.registerInputTarget(submap_cloud_);
    gicp_.target_kdtree_ = submap_kdtree_;
    gicp_.setTargetCovariances(submap_normals_);
    submap_hasChanged_ = false;
  }

  if (current_scan_on_device_) {
    gicp_.alignDeviceOnly();
  } else {
    auto aligned = pcl::make_shared<pcl::PointCloud<PointType>>();
    gicp_.align(*aligned);
  }

  T_corr_ = gicp_.getFinalTransformation();
  T_ = T_corr_ * T_prior_;
  auto t1 = std::chrono::steady_clock::now();
  align_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

  auto t2 = std::chrono::steady_clock::now();
  propagateGICP();
  updateState();
  auto t3 = std::chrono::steady_clock::now();
  geo_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
}

bool OdomOneAPI::imuMeasFromTimeRange(
  double start_time, double end_time,
  boost::circular_buffer<ImuMeas>::reverse_iterator & begin_imu_it,
  boost::circular_buffer<ImuMeas>::reverse_iterator & end_imu_it)
{
  if (imu_buffer_.empty() || imu_buffer_.front().stamp < end_time) {
    return false;
  }

  auto imu_it = imu_buffer_.begin();
  auto last_imu_it = imu_it;
  imu_it++;
  while (imu_it != imu_buffer_.end() && imu_it->stamp >= end_time) {
    last_imu_it = imu_it;
    imu_it++;
  }

  while (imu_it != imu_buffer_.end() && imu_it->stamp >= start_time) {
    imu_it++;
  }

  if (imu_it == imu_buffer_.end()) {
    return false;
  }
  imu_it++;

  end_imu_it = boost::circular_buffer<ImuMeas>::reverse_iterator(last_imu_it);
  begin_imu_it = boost::circular_buffer<ImuMeas>::reverse_iterator(imu_it);
  return true;
}

std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> OdomOneAPI::integrateImu(
  double start_time, Eigen::Quaternionf q_init, Eigen::Vector3f p_init, Eigen::Vector3f v_init,
  const std::vector<double> & sorted_timestamps)
{
  const std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> empty;
  if (sorted_timestamps.empty() || start_time > sorted_timestamps.front()) {
    return empty;
  }

  boost::circular_buffer<ImuMeas>::reverse_iterator begin_imu_it;
  boost::circular_buffer<ImuMeas>::reverse_iterator end_imu_it;
  if (!imuMeasFromTimeRange(start_time, sorted_timestamps.back(), begin_imu_it, end_imu_it)) {
    return empty;
  }

  // Reject integration across large IMU gaps (e.g. sensor dropout or cold GPU JIT pause)
  // so cubic jerk interpolation cannot explode on stale timestamps.
  if ((sorted_timestamps.back() - start_time) > 0.5) {
    return empty;
  }
  for (auto it = begin_imu_it; (it + 1) != end_imu_it; ++it) {
    if (((it + 1)->stamp - it->stamp) > 0.1) {
      return empty;
    }
  }

  const ImuMeas & f1 = *begin_imu_it;
  const ImuMeas & f2 = *(begin_imu_it + 1);

  double dt = f2.dt;
  double idt = start_time - f1.stamp;

  Eigen::Vector3f alpha_dt = f2.ang_vel - f1.ang_vel;
  Eigen::Vector3f alpha = alpha_dt / static_cast<float>(dt);
  Eigen::Vector3f omega_i = -(f1.ang_vel + 0.5f * alpha * static_cast<float>(idt));

  q_init = Eigen::Quaternionf(
    q_init.w() - 0.5f *
                   (q_init.x() * omega_i[0] + q_init.y() * omega_i[1] + q_init.z() * omega_i[2]) *
                   static_cast<float>(idt),
    q_init.x() + 0.5f *
                   (q_init.w() * omega_i[0] - q_init.z() * omega_i[1] + q_init.y() * omega_i[2]) *
                   static_cast<float>(idt),
    q_init.y() + 0.5f *
                   (q_init.z() * omega_i[0] + q_init.w() * omega_i[1] - q_init.x() * omega_i[2]) *
                   static_cast<float>(idt),
    q_init.z() + 0.5f *
                   (q_init.x() * omega_i[1] - q_init.y() * omega_i[0] + q_init.w() * omega_i[2]) *
                   static_cast<float>(idt));
  q_init.normalize();

  Eigen::Vector3f omega = f1.ang_vel + 0.5f * alpha_dt;
  Eigen::Quaternionf q2(
    q_init.w() - 0.5f * (q_init.x() * omega[0] + q_init.y() * omega[1] + q_init.z() * omega[2]) *
                   static_cast<float>(dt),
    q_init.x() + 0.5f * (q_init.w() * omega[0] - q_init.z() * omega[1] + q_init.y() * omega[2]) *
                   static_cast<float>(dt),
    q_init.y() + 0.5f * (q_init.z() * omega[0] + q_init.w() * omega[1] - q_init.x() * omega[2]) *
                   static_cast<float>(dt),
    q_init.z() + 0.5f * (q_init.x() * omega[1] - q_init.y() * omega[0] + q_init.w() * omega[2]) *
                   static_cast<float>(dt));
  q2.normalize();

  Eigen::Vector3f a1 = q_init._transformVector(f1.lin_accel);
  a1[2] -= static_cast<float>(params_.gravity);

  Eigen::Vector3f a2 = q2._transformVector(f2.lin_accel);
  a2[2] -= static_cast<float>(params_.gravity);

  Eigen::Vector3f j = (a2 - a1) / static_cast<float>(dt);
  float idt_f = static_cast<float>(idt);
  v_init -= a1 * idt_f + 0.5f * j * idt_f * idt_f;
  p_init -= v_init * idt_f + 0.5f * a1 * idt_f * idt_f + (1.0f / 6.0f) * j * idt_f * idt_f * idt_f;

  return integrateImuInternal(q_init, p_init, v_init, sorted_timestamps, begin_imu_it, end_imu_it);
}

std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>>
OdomOneAPI::integrateImuInternal(
  Eigen::Quaternionf q_init, Eigen::Vector3f p_init, Eigen::Vector3f v_init,
  const std::vector<double> & sorted_timestamps,
  boost::circular_buffer<ImuMeas>::reverse_iterator begin_imu_it,
  boost::circular_buffer<ImuMeas>::reverse_iterator end_imu_it)
{
  std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> imu_se3;

  Eigen::Quaternionf q = q_init;
  Eigen::Vector3f p = p_init;
  Eigen::Vector3f v = v_init;
  Eigen::Vector3f a = q._transformVector(begin_imu_it->lin_accel);
  a[2] -= static_cast<float>(params_.gravity);

  auto prev_imu_it = begin_imu_it;
  auto imu_it = prev_imu_it + 1;
  auto stamp_it = sorted_timestamps.begin();

  for (; imu_it != end_imu_it; imu_it++) {
    const ImuMeas & f0 = *prev_imu_it;
    const ImuMeas & f = *imu_it;

    double dt = f.dt;
    float dt_f = static_cast<float>(dt);

    Eigen::Vector3f alpha_dt = f.ang_vel - f0.ang_vel;
    Eigen::Vector3f alpha = alpha_dt / dt_f;
    Eigen::Vector3f omega = f0.ang_vel + 0.5f * alpha_dt;

    q = Eigen::Quaternionf(
      q.w() - 0.5f * (q.x() * omega[0] + q.y() * omega[1] + q.z() * omega[2]) * dt_f,
      q.x() + 0.5f * (q.w() * omega[0] - q.z() * omega[1] + q.y() * omega[2]) * dt_f,
      q.y() + 0.5f * (q.z() * omega[0] + q.w() * omega[1] - q.x() * omega[2]) * dt_f,
      q.z() + 0.5f * (q.x() * omega[1] - q.y() * omega[0] + q.w() * omega[2]) * dt_f);
    q.normalize();

    Eigen::Vector3f a0 = a;
    a = q._transformVector(f.lin_accel);
    a[2] -= static_cast<float>(params_.gravity);

    Eigen::Vector3f j_dt = a - a0;
    Eigen::Vector3f j = j_dt / dt_f;

    while (stamp_it != sorted_timestamps.end() && *stamp_it <= f.stamp) {
      float idt = static_cast<float>(*stamp_it - f0.stamp);
      Eigen::Vector3f omega_i = f0.ang_vel + 0.5f * alpha * idt;

      Eigen::Quaternionf q_i(
        q.w() - 0.5f * (q.x() * omega_i[0] + q.y() * omega_i[1] + q.z() * omega_i[2]) * idt,
        q.x() + 0.5f * (q.w() * omega_i[0] - q.z() * omega_i[1] + q.y() * omega_i[2]) * idt,
        q.y() + 0.5f * (q.z() * omega_i[0] + q.w() * omega_i[1] - q.x() * omega_i[2]) * idt,
        q.z() + 0.5f * (q.x() * omega_i[1] - q.y() * omega_i[0] + q.w() * omega_i[2]) * idt);
      q_i.normalize();

      Eigen::Vector3f p_i =
        p + v * idt + 0.5f * a0 * idt * idt + (1.0f / 6.0f) * j * idt * idt * idt;

      Eigen::Matrix4f T = Eigen::Matrix4f::Identity();
      T.block<3, 3>(0, 0) = q_i.toRotationMatrix();
      T.block<3, 1>(0, 3) = p_i;
      imu_se3.push_back(T);
      stamp_it++;
    }

    p += v * dt_f + 0.5f * a0 * dt_f * dt_f + (1.0f / 6.0f) * j_dt * dt_f * dt_f;
    v += a0 * dt_f + 0.5f * j_dt * dt_f;
    prev_imu_it = imu_it;
  }

  return imu_se3;
}

void OdomOneAPI::propagateGICP()
{
  lidarPose_.p << T_(0, 3), T_(1, 3), T_(2, 3);
  Eigen::Matrix3f rotSO3 = T_.block<3, 3>(0, 0);
  Eigen::Quaternionf q(rotSO3);
  q.normalize();
  lidarPose_.q = q;
}

void OdomOneAPI::propagateState()
{
  std::lock_guard<std::mutex> lock(geo_.mtx);

  float dt = static_cast<float>(imu_meas_.dt);
  Eigen::Quaternionf qhat = state_.q, omega;
  Eigen::Vector3f world_accel = qhat._transformVector(imu_meas_.lin_accel);
  float grav = static_cast<float>(params_.gravity);

  state_.p[0] += state_.v.lin.w[0] * dt + 0.5f * dt * dt * world_accel[0];
  state_.p[1] += state_.v.lin.w[1] * dt + 0.5f * dt * dt * world_accel[1];
  state_.p[2] += state_.v.lin.w[2] * dt + 0.5f * dt * dt * (world_accel[2] - grav);

  state_.v.lin.w[0] += world_accel[0] * dt;
  state_.v.lin.w[1] += world_accel[1] * dt;
  state_.v.lin.w[2] += (world_accel[2] - grav) * dt;
  state_.v.lin.b = state_.q.toRotationMatrix().inverse() * state_.v.lin.w;

  omega.w() = 0.f;
  omega.vec() = imu_meas_.ang_vel;
  Eigen::Quaternionf tmp = qhat * omega;
  state_.q.w() += 0.5f * dt * tmp.w();
  state_.q.vec() += 0.5f * dt * tmp.vec();
  state_.q.normalize();

  state_.v.ang.b = imu_meas_.ang_vel;
  state_.v.ang.w = state_.q.toRotationMatrix() * state_.v.ang.b;
}

void OdomOneAPI::updateState()
{
  std::lock_guard<std::mutex> lock(geo_.mtx);

  Eigen::Vector3f pin = lidarPose_.p;
  Eigen::Quaternionf qin = lidarPose_.q;
  float dt = static_cast<float>(scan_stamp_ - prev_scan_stamp_);
  if (!std::isfinite(dt) || dt < 0.0f) {
    dt = 0.0f;
  } else if (dt > 0.2f) {
    dt = 0.2f;
  }

  Eigen::Quaternionf qhat = state_.q;
  Eigen::Quaternionf qe = qhat.conjugate() * qin;

  float sgn = (qe.w() < 0.f) ? -1.f : 1.f;

  Eigen::Quaternionf qcorr;
  qcorr.w() = 1.f - std::abs(qe.w());
  qcorr.vec() = sgn * qe.vec();
  qcorr = qhat * qcorr;

  Eigen::Vector3f err = pin - state_.p;
  Eigen::Vector3f err_body = qhat.conjugate()._transformVector(err);

  float abias_max = static_cast<float>(params_.geo_abias_max);
  float gbias_max = static_cast<float>(params_.geo_gbias_max);

  state_.b.accel -= dt * static_cast<float>(params_.geo_Kab) * err_body;
  state_.b.accel = state_.b.accel.array().min(abias_max).max(-abias_max);

  state_.b.gyro[0] -= dt * static_cast<float>(params_.geo_Kgb) * qe.w() * qe.x();
  state_.b.gyro[1] -= dt * static_cast<float>(params_.geo_Kgb) * qe.w() * qe.y();
  state_.b.gyro[2] -= dt * static_cast<float>(params_.geo_Kgb) * qe.w() * qe.z();
  state_.b.gyro = state_.b.gyro.array().min(gbias_max).max(-gbias_max);

  state_.p += dt * static_cast<float>(params_.geo_Kp) * err;
  state_.v.lin.w += dt * static_cast<float>(params_.geo_Kv) * err;

  state_.q.w() += dt * static_cast<float>(params_.geo_Kq) * qcorr.w();
  state_.q.x() += dt * static_cast<float>(params_.geo_Kq) * qcorr.x();
  state_.q.y() += dt * static_cast<float>(params_.geo_Kq) * qcorr.y();
  state_.q.z() += dt * static_cast<float>(params_.geo_Kq) * qcorr.z();
  state_.q.normalize();

  geo_.prev_p = state_.p;
  geo_.prev_q = state_.q;
  geo_.prev_vel = state_.v.lin.w;
}

void OdomOneAPI::computeMetrics()
{
  computeSpaciousness();
  computeDensity();
}

void OdomOneAPI::computeSpaciousness()
{
  std::vector<float> ds;
  ds.reserve(original_scan_->points.size());
  for (const auto & pt : original_scan_->points) {
    ds.push_back(std::sqrt(pt.x * pt.x + pt.y * pt.y));
  }
  if (ds.empty()) {
    metrics_.spaciousness.assign(1, median_spaciousness_prev_);
    return;
  }
  std::nth_element(ds.begin(), ds.begin() + ds.size() / 2, ds.end());
  float median_curr = ds[ds.size() / 2];
  if (median_spaciousness_prev_ == 0.0f) {
    median_spaciousness_prev_ = median_curr;
  }
  float median_lpf = 0.95f * median_spaciousness_prev_ + 0.05f * median_curr;
  median_spaciousness_prev_ = median_lpf;
  metrics_.spaciousness.assign(1, median_lpf);
}

void OdomOneAPI::computeDensity()
{
  float density = geo_.first_opt_done ? gicp_.source_density_ : 0.0f;
  if (density_prev_ == 0.0f) {
    density_prev_ = density;
  }
  float density_lpf = 0.95f * density_prev_ + 0.05f * density;
  density_prev_ = density_lpf;
  metrics_.density.assign(1, density_lpf);
}

void OdomOneAPI::setAdaptiveParams()
{
  float sp = metrics_.spaciousness.back();
  if (sp < 0.5f) sp = 0.5f;
  if (sp > 5.0f) sp = 5.0f;
  params_.keyframe_thresh_dist = sp;

  float den = metrics_.density.back();
  float max_corr = static_cast<float>(params_.gicp_max_corr_dist);
  if (den < 0.5f * max_corr) den = 0.5f * max_corr;
  if (den > 2.0f * max_corr) den = 2.0f * max_corr;
  if (sp < 5.0f) den = 0.5f * max_corr;
  if (sp > 5.0f) den = 2.0f * max_corr;

  gicp_.setMaxCorrespondenceDistance(den);
#if DLIO_HAS_QHULL
  concave_hull_.setAlpha(params_.keyframe_thresh_dist);
#endif
}

void OdomOneAPI::computeConvexHull()
{
  if (num_processed_keyframes_ < 4) {
    return;
  }
  keyframe_convex_.clear();
#if DLIO_HAS_QHULL
  auto cloud = pcl::make_shared<pcl::PointCloud<PointType>>();
  for (int i = 0; i < num_processed_keyframes_; i++) {
    PointType pt;
    pt.x = keyframes_[i].first.first[0];
    pt.y = keyframes_[i].first.first[1];
    pt.z = keyframes_[i].first.first[2];
    cloud->push_back(pt);
  }
  convex_hull_.setInputCloud(cloud);
  auto convex_points = pcl::make_shared<pcl::PointCloud<PointType>>();
  convex_hull_.reconstruct(*convex_points);

  auto convex_hull_point_idx = pcl::make_shared<pcl::PointIndices>();
  convex_hull_.getHullPointIndices(*convex_hull_point_idx);

  for (int idx : convex_hull_point_idx->indices) {
    keyframe_convex_.push_back(idx);
  }
#else
  static const Eigen::Vector3f dirs[14] = {
    {1, 0, 0},  {-1, 0, 0}, {0, 1, 0},   {0, -1, 0}, {0, 0, 1},   {0, 0, -1},  {1, 1, 1},
    {1, 1, -1}, {1, -1, 1}, {1, -1, -1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, 1}, {-1, -1, -1}};
  for (const auto & d : dirs) {
    float max_proj = -std::numeric_limits<float>::infinity();
    int best_i = 0;
    for (int i = 0; i < num_processed_keyframes_; ++i) {
      float proj = keyframes_[i].first.first.dot(d);
      if (proj > max_proj) {
        max_proj = proj;
        best_i = i;
      }
    }
    keyframe_convex_.push_back(best_i);
  }
  std::sort(keyframe_convex_.begin(), keyframe_convex_.end());
  keyframe_convex_.erase(
    std::unique(keyframe_convex_.begin(), keyframe_convex_.end()), keyframe_convex_.end());
#endif
}

void OdomOneAPI::computeConcaveHull()
{
  if (num_processed_keyframes_ < 5) {
    return;
  }
  keyframe_concave_.clear();
#if DLIO_HAS_QHULL
  auto cloud = pcl::make_shared<pcl::PointCloud<PointType>>();
  for (int i = 0; i < num_processed_keyframes_; i++) {
    PointType pt;
    pt.x = keyframes_[i].first.first[0];
    pt.y = keyframes_[i].first.first[1];
    pt.z = keyframes_[i].first.first[2];
    cloud->push_back(pt);
  }
  concave_hull_.setInputCloud(cloud);
  auto concave_points = pcl::make_shared<pcl::PointCloud<PointType>>();
  concave_hull_.reconstruct(*concave_points);

  auto concave_hull_point_idx = pcl::make_shared<pcl::PointIndices>();
  concave_hull_.getHullPointIndices(*concave_hull_point_idx);

  for (int idx : concave_hull_point_idx->indices) {
    keyframe_concave_.push_back(idx);
  }
#else
  for (int i = 0; i < num_processed_keyframes_; ++i) {
    keyframe_concave_.push_back(i);
  }
#endif
}

void OdomOneAPI::updateKeyframes()
{
  float closest_d = std::numeric_limits<float>::infinity();
  int closest_idx = 0;
  int keyframes_idx = 0;
  int num_nearby = 0;

  for (const auto & k : keyframes_) {
    float delta_d = (state_.p - k.first.first).norm();
    if (delta_d <= static_cast<float>(params_.keyframe_thresh_dist) * 1.5f) {
      ++num_nearby;
    }
    if (delta_d < closest_d) {
      closest_d = delta_d;
      closest_idx = keyframes_idx;
    }
    keyframes_idx++;
  }

  Eigen::Vector3f closest_pose = keyframes_[closest_idx].first.first;
  Eigen::Quaternionf closest_pose_r = keyframes_[closest_idx].first.second;

  float dd = (state_.p - closest_pose).norm();
  Eigen::Quaternionf dq;
  if (state_.q.dot(closest_pose_r) < 0.f) {
    Eigen::Quaternionf lq = closest_pose_r;
    lq.w() *= -1.f;
    lq.x() *= -1.f;
    lq.y() *= -1.f;
    lq.z() *= -1.f;
    dq = state_.q * lq.inverse();
  } else {
    dq = state_.q * closest_pose_r.inverse();
  }

  double theta_rad =
    2.0 * std::atan2(std::sqrt(dq.x() * dq.x() + dq.y() * dq.y() + dq.z() * dq.z()), dq.w());
  double theta_deg = theta_rad * (180.0 / M_PI);

  bool newKeyframe = false;
  if (
    std::abs(dd) > params_.keyframe_thresh_dist ||
    std::abs(theta_deg) > params_.keyframe_thresh_rot) {
    newKeyframe = true;
  }
  if (std::abs(dd) <= params_.keyframe_thresh_dist) {
    newKeyframe = false;
  }
  if (
    std::abs(dd) <= params_.keyframe_thresh_dist &&
    std::abs(theta_deg) > params_.keyframe_thresh_rot && num_nearby <= 1) {
    newKeyframe = true;
  }

  if (newKeyframe) {
    ensureCurrentScanHost();
    keyframes_.push_back(std::make_pair(std::make_pair(lidarPose_.p, lidarPose_.q), current_scan_));
    keyframe_timestamps_.push_back(scan_header_stamp_);
    keyframe_normals_.push_back(gicp_.getSourceCovariances());
    keyframe_transformations_.push_back(T_corr_);
  }
}

void OdomOneAPI::pushSubmapIndices(
  const std::vector<float> & dists, int k, const std::vector<int> & frames)
{
  if (dists.empty() || k <= 0) {
    return;
  }
  std::priority_queue<float> pq;
  for (auto d : dists) {
    if (static_cast<int>(pq.size()) >= k && pq.top() > d) {
      pq.push(d);
      pq.pop();
    } else if (static_cast<int>(pq.size()) < k) {
      pq.push(d);
    }
  }
  float kth_element = pq.top();
  for (size_t i = 0; i < dists.size(); ++i) {
    if (dists[i] <= kth_element) {
      submap_kf_idx_curr_.push_back(frames[i]);
    }
  }
}

void OdomOneAPI::buildSubmap(State vehicle_state)
{
  submap_kf_idx_curr_.clear();

  std::vector<float> ds;
  std::vector<int> keyframe_nn;
  for (int i = 0; i < num_processed_keyframes_; i++) {
    float d = (vehicle_state.p - keyframes_[i].first.first).norm();
    ds.push_back(d);
    keyframe_nn.push_back(i);
  }

  pushSubmapIndices(ds, params_.submap_knn, keyframe_nn);

  computeConvexHull();
  std::vector<float> convex_ds;
  for (const auto & c : keyframe_convex_) {
    convex_ds.push_back(ds[c]);
  }
  pushSubmapIndices(convex_ds, params_.submap_kcv, keyframe_convex_);

  computeConcaveHull();
  std::vector<float> concave_ds;
  for (const auto & c : keyframe_concave_) {
    concave_ds.push_back(ds[c]);
  }
  pushSubmapIndices(concave_ds, params_.submap_kcc, keyframe_concave_);

  std::sort(submap_kf_idx_curr_.begin(), submap_kf_idx_curr_.end());
  std::sort(submap_kf_idx_prev_.begin(), submap_kf_idx_prev_.end());

  auto last = std::unique(submap_kf_idx_curr_.begin(), submap_kf_idx_curr_.end());
  submap_kf_idx_curr_.erase(last, submap_kf_idx_curr_.end());

  if (submap_kf_idx_curr_ != submap_kf_idx_prev_) {
    submap_hasChanged_ = true;

    auto submap_cloud = pcl::make_shared<pcl::PointCloud<PointType>>();
    auto submap_normals = std::make_shared<nano_gicp::CovarianceList>();

    for (auto k : submap_kf_idx_curr_) {
      submap_cloud->points.insert(
        submap_cloud->points.end(), keyframes_[k].second->points.begin(),
        keyframes_[k].second->points.end());
      submap_normals->insert(
        std::end(*submap_normals), std::begin(*(keyframe_normals_[k])),
        std::end(*(keyframe_normals_[k])));
    }
    submap_cloud->width = static_cast<std::uint32_t>(submap_cloud->points.size());
    submap_cloud->height = 1;
    submap_cloud->is_dense = true;

    submap_cloud_ = submap_cloud;
    submap_normals_ = submap_normals;

    gicp_temp_.clearTarget();
    gicp_temp_.setQueue(getQueue());
    gicp_temp_.setInputTarget(submap_cloud_);
    submap_kdtree_ = gicp_temp_.target_kdtree_;
    submap_kf_idx_prev_ = submap_kf_idx_curr_;
  }
}

void OdomOneAPI::buildKeyframesAndSubmap(State vehicle_state)
{
  for (int i = num_processed_keyframes_; i < static_cast<int>(keyframes_.size()); i++) {
    pcl::PointCloud<PointType>::ConstPtr raw_keyframe = keyframes_[i].second;
    std::shared_ptr<const nano_gicp::CovarianceList> raw_covariances = keyframe_normals_[i];
    Eigen::Matrix4f T = keyframe_transformations_[i];
    Eigen::Matrix4d Td = T.cast<double>();

    auto transformed_keyframe = pcl::make_shared<pcl::PointCloud<PointType>>(*raw_keyframe);
    for (std::size_t pt_idx = 0; pt_idx < transformed_keyframe->points.size(); ++pt_idx) {
      auto & pt = transformed_keyframe->points[pt_idx];
      pt.getVector4fMap()[3] = 1.0f;
      pt.getVector4fMap() = T * pt.getVector4fMap();
    }

    auto transformed_covariances =
      std::make_shared<nano_gicp::CovarianceList>(raw_covariances->size());
    std::transform(
      raw_covariances->begin(), raw_covariances->end(), transformed_covariances->begin(),
      [&Td](const Eigen::Matrix4d & cov) -> Eigen::Matrix4d {
        return (Td * cov * Td.transpose()).eval();
      });

    ++num_processed_keyframes_;
    keyframes_[i].second = transformed_keyframe;
    keyframe_normals_[i] = transformed_covariances;
  }

  buildSubmap(vehicle_state);
}

}  // namespace oneapi
}  // namespace dlio
