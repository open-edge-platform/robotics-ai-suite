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

#pragma once

#include <sycl/sycl.hpp>

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/oneapi/point_cloud.h>

#include "dlio/dlio.h"
#include "nano_gicp/oneapi/nano_gicp_oneapi.h"

namespace dlio
{
namespace oneapi
{

class OdomOneAPI
{
public:
  struct State
  {
    Eigen::Vector3f p{Eigen::Vector3f::Zero()};
    Eigen::Quaternionf q{Eigen::Quaternionf::Identity()};
    struct Velocity
    {
      struct Frames
      {
        Eigen::Vector3f b{Eigen::Vector3f::Zero()};
        Eigen::Vector3f w{Eigen::Vector3f::Zero()};
      };
      Frames lin;
      Frames ang;
    } v;
    struct ImuBias
    {
      Eigen::Vector3f gyro{Eigen::Vector3f::Zero()};
      Eigen::Vector3f accel{Eigen::Vector3f::Zero()};
    } b;
  };

  struct Pose
  {
    Eigen::Vector3f p{Eigen::Vector3f::Zero()};
    Eigen::Quaternionf q{Eigen::Quaternionf::Identity()};
  };

  explicit OdomOneAPI(
    const OdometryParams & params = OdometryParams(), sycl::queue * queue = nullptr);
  ~OdomOneAPI() = default;

  void setQueue(sycl::queue & queue);
  sycl::queue & getQueue() const;

  void reset();
  void setNumThreads(int n);
  void setExtrinsics(
    const Eigen::Vector3f & t_base_to_imu, const Eigen::Matrix3f & R_base_to_imu,
    const Eigen::Vector3f & t_base_to_lidar, const Eigen::Matrix3f & R_base_to_lidar);

  void processImu(const ImuMeasurement & imu_raw);
  FrameBreakdown processScan(
    double header_stamp, const pcl::PointCloud<PointType>::ConstPtr & raw_scan,
    SensorType sensor = SensorType::OUSTER);

  const State & getState() const { return state_; }
  const Pose & getLidarPose() const { return lidarPose_; }
  bool isInitialized() const { return dlio_initialized_; }
  bool isImuCalibrated() const { return imu_calibrated_; }
  double getLastTimestamp() const { return std::max(prev_imu_stamp_, scan_stamp_); }
  const std::vector<std::pair<Eigen::Vector3f, Eigen::Quaternionf>> & getTrajectory() const
  {
    return trajectory_;
  }
  const std::vector<FrameBreakdown> & getFrameBreakdowns() const { return breakdowns_; }
  std::size_t getNumKeyframes() const { return keyframes_.size(); }
  pcl::PointCloud<PointType>::ConstPtr getCurrentScan();
  pcl::PointCloud<PointType>::ConstPtr getSubmapCloud() const { return submap_cloud_; }

private:
  struct ImuMeas
  {
    double stamp{0.0};
    double dt{0.0};
    Eigen::Vector3f ang_vel{Eigen::Vector3f::Zero()};
    Eigen::Vector3f lin_accel{Eigen::Vector3f::Zero()};
  };

  struct Extrinsics
  {
    struct SE3
    {
      Eigen::Vector3f t{Eigen::Vector3f::Zero()};
      Eigen::Matrix3f R{Eigen::Matrix3f::Identity()};
    };
    SE3 baselink2imu;
    SE3 baselink2lidar;
    Eigen::Matrix4f baselink2imu_T{Eigen::Matrix4f::Identity()};
    Eigen::Matrix4f baselink2lidar_T{Eigen::Matrix4f::Identity()};
  };

  struct Geo
  {
    bool first_opt_done{false};
    std::mutex mtx;
    double dp{0.0};
    double dq_deg{0.0};
    Eigen::Vector3f prev_p{Eigen::Vector3f::Zero()};
    Eigen::Quaternionf prev_q{Eigen::Quaternionf::Identity()};
    Eigen::Vector3f prev_vel{Eigen::Vector3f::Zero()};
  };

  struct Metrics
  {
    std::vector<float> spaciousness;
    std::vector<float> density;
  };

  ImuMeasurement transformImu(const ImuMeasurement & imu_raw);
  void getScanInput(
    double header_stamp, const pcl::PointCloud<PointType>::ConstPtr & raw_scan, SensorType sensor);
  void preprocessPoints(double & deskew_ms, double & voxel_ms);
  void deskewPointcloud();
  void ensureCurrentScanHost();
  void initializeInputTarget();
  void setInputSource();
  void initializeDLIO();
  void getNextPose(double & align_ms, double & geo_ms);

  bool imuMeasFromTimeRange(
    double start_time, double end_time,
    boost::circular_buffer<ImuMeas>::reverse_iterator & begin_imu_it,
    boost::circular_buffer<ImuMeas>::reverse_iterator & end_imu_it);
  std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> integrateImu(
    double start_time, Eigen::Quaternionf q_init, Eigen::Vector3f p_init, Eigen::Vector3f v_init,
    const std::vector<double> & sorted_timestamps);
  std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> integrateImuInternal(
    Eigen::Quaternionf q_init, Eigen::Vector3f p_init, Eigen::Vector3f v_init,
    const std::vector<double> & sorted_timestamps,
    boost::circular_buffer<ImuMeas>::reverse_iterator begin_imu_it,
    boost::circular_buffer<ImuMeas>::reverse_iterator end_imu_it);

  void propagateGICP();
  void propagateState();
  void updateState();

  void setAdaptiveParams();
  void computeMetrics();
  void computeSpaciousness();
  void computeDensity();

  void updateKeyframes();
  void computeConvexHull();
  void computeConcaveHull();
  void pushSubmapIndices(const std::vector<float> & dists, int k, const std::vector<int> & frames);
  void buildSubmap(State vehicle_state);
  void buildKeyframesAndSubmap(State vehicle_state);

  OdometryParams params_;
  sycl::queue * queue_{nullptr};
  Extrinsics extrinsics_;
  State state_;
  Pose lidarPose_;
  Pose imuPose_;
  Geo geo_;
  Metrics metrics_;

  bool dlio_initialized_{false};
  bool first_valid_scan_{false};
  bool first_imu_received_{false};
  bool imu_calibrated_{false};
  bool submap_hasChanged_{true};
  bool gicp_hasConverged_{false};
  bool deskew_status_{false};
  int deskew_size_{0};

  int calib_samples_{0};
  Eigen::Vector3f gyro_avg_{Eigen::Vector3f::Zero()};
  Eigen::Vector3f accel_avg_{Eigen::Vector3f::Zero()};
  double prev_transform_imu_stamp_{0.0};
  Eigen::Vector3f ang_vel_cg_prev_{Eigen::Vector3f::Zero()};
  float median_spaciousness_prev_{0.0f};
  float density_prev_{0.0f};

  SensorType sensor_{SensorType::OUSTER};

  pcl::CropBox<PointType> crop_;
  pcl::oneapi::VoxelGrid<pcl::PointXYZ> voxel_oneapi_;

  pcl::oneapi::DeviceArray<sycl::float4> d_deskew_pts_;
  pcl::oneapi::DeviceArray<int> d_deskew_fidx_;
  pcl::oneapi::DeviceArray<float> d_deskew_tfs_;
  pcl::oneapi::PointCloudDev<pcl::PointXYZ> d_voxel_out_;
  std::size_t d_deskew_n_{0};
  bool deskew_on_device_{false};
  bool current_scan_on_device_{false};
  sycl::event deskew_event_{};
  sycl::event voxel_event_{};

  pcl::PointCloud<PointType>::ConstPtr original_scan_;
  pcl::PointCloud<PointType>::ConstPtr deskewed_scan_;
  pcl::PointCloud<PointType>::ConstPtr current_scan_;

#if DLIO_HAS_QHULL
  pcl::ConvexHull<PointType> convex_hull_;
  pcl::ConcaveHull<PointType> concave_hull_;
#endif
  std::vector<int> keyframe_convex_;
  std::vector<int> keyframe_concave_;

  std::vector<
    std::pair<std::pair<Eigen::Vector3f, Eigen::Quaternionf>, pcl::PointCloud<PointType>::ConstPtr>>
    keyframes_;
  std::vector<double> keyframe_timestamps_;
  std::vector<std::shared_ptr<const nano_gicp::CovarianceList>> keyframe_normals_;
  std::vector<Eigen::Matrix4f, Eigen::aligned_allocator<Eigen::Matrix4f>> keyframe_transformations_;
  int num_processed_keyframes_{0};

  pcl::PointCloud<PointType>::ConstPtr submap_cloud_;
  std::shared_ptr<const nano_gicp::CovarianceList> submap_normals_;
  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr submap_kdtree_;
  std::vector<int> submap_kf_idx_curr_;
  std::vector<int> submap_kf_idx_prev_;

  double scan_header_stamp_{0.0};
  double scan_stamp_{0.0};
  double prev_scan_stamp_{0.0};
  double first_scan_stamp_{0.0};
  double elapsed_time_{0.0};

  bool first_imu_stamp_set_{false};
  double first_imu_stamp_{0.0};
  double prev_imu_stamp_{0.0};
  ImuMeas imu_meas_;
  boost::circular_buffer<ImuMeas> imu_buffer_;
  Eigen::Matrix3f imu_accel_sm_{Eigen::Matrix3f::Identity()};

  nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp_;
  nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp_temp_;

  Eigen::Matrix4f T_{Eigen::Matrix4f::Identity()};
  Eigen::Matrix4f T_prior_{Eigen::Matrix4f::Identity()};
  Eigen::Matrix4f T_corr_{Eigen::Matrix4f::Identity()};

  std::vector<std::pair<Eigen::Vector3f, Eigen::Quaternionf>> trajectory_;
  std::vector<FrameBreakdown> breakdowns_;
};

}  // namespace oneapi
}  // namespace dlio
