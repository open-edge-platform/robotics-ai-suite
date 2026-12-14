/***********************************************************
 *                                                         *
 * Copyright (c)                                           *
 *                                                         *
 * The Verifiable & Control-Theoretic Robotics (VECTR) Lab *
 * University of California, Los Angeles                   *
 *                                                         *
 * Authors: Kenny J. Chen, Ryan Nemiroff, Brett T. Lopez   *
 * Contact: {kennyjchen, ryguyn, btlopez}@ucla.edu         *
 *                                                         *
 ***********************************************************/

#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <ios>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <queue>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// BOOST
#include <boost/algorithm/string.hpp>
#include <boost/circular_buffer.hpp>
#include <boost/format.hpp>
#include <boost/range/adaptor/adjacent_filtered.hpp>
#include <boost/range/adaptor/indexed.hpp>

// Eigen
#include <Eigen/Core>
#include <Eigen/Dense>
#include <Eigen/Geometry>

// PCL
#include <pcl/pcl_base.h>
#include <pcl/impl/pcl_base.hpp>
#include <pcl/common/transforms.h>
#include <pcl/common/impl/transforms.hpp>
#include <pcl/filters/crop_box.h>
#include <pcl/filters/impl/crop_box.hpp>
#include <pcl/filters/impl/filter.hpp>
#include <pcl/filters/impl/filter_indices.hpp>
#include <pcl/filters/impl/voxel_grid.hpp>
#include <pcl/filters/statistical_outlier_removal.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/kdtree/kdtree_flann.h>
#include <pcl/kdtree/impl/kdtree_flann.hpp>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/registration/registration.h>
#include <pcl/registration/impl/registration.hpp>
#include <pcl/search/kdtree.h>
#include <pcl/search/impl/kdtree.hpp>
#include <pcl/search/organized.h>
#include <pcl/search/impl/organized.hpp>
#include <pcl/search/search.h>
#include <pcl/search/impl/search.hpp>
#if __has_include(<pcl/surface/concave_hull.h>)
#include <pcl/surface/concave_hull.h>
#include <pcl/surface/convex_hull.h>
#include <pcl/surface/impl/concave_hull.hpp>
#include <pcl/surface/impl/convex_hull.hpp>
#define DLIO_HAS_QHULL 1
#else
#define DLIO_HAS_QHULL 0
#endif

template <typename T>
inline std::string to_string_with_precision(const T a_value, const int n = 6)
{
  std::ostringstream out;
  out.precision(n);
  out << std::fixed << a_value;
  return out.str();
}

namespace dlio
{

enum class SensorType
{
  OUSTER,
  VELODYNE,
  HESAI,
  LIVOX,
  UNKNOWN
};

struct EIGEN_ALIGN16 Point
{
  Point() : data{0.f, 0.f, 0.f, 1.f}, intensity(0.f), t(0), time(0.f), timestamp(0.0) {}

  PCL_ADD_POINT4D;
  float intensity;   // intensity
  std::uint32_t t;   // (Ouster) time since beginning of scan in nanoseconds
  float time;        // (Velodyne) time since beginning of scan in seconds
  double timestamp;  // (Hesai/Livox) absolute timestamp
  EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

struct ImuMeasurement
{
  double stamp{0.0};
  Eigen::Vector3f ang_vel{Eigen::Vector3f::Zero()};
  Eigen::Vector3f lin_accel{Eigen::Vector3f::Zero()};
};

struct OdometryParams
{
  int num_threads{4};
  bool verbose{false};
  bool deskew{true};
  double gravity{9.80665};
  bool time_offset{true};
  bool adaptive_params{true};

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

  double crop_size{1.0};
  bool vf_use{true};
  double vf_res{0.25};

  bool imu_calibrate{true};
  bool calibrate_gyro{true};
  bool calibrate_accel{true};
  bool gravity_align{true};
  double imu_calib_time{3.0};
  int imu_buffer_size{5000};

  int gicp_min_num_points{64};
  int gicp_k_correspondences{20};
  double gicp_max_corr_dist{2.0};
  int gicp_max_iter{32};
  double gicp_transformation_ep{1e-4};
  double gicp_rotation_ep{1e-4};
  double gicp_init_lambda_factor{1e-9};

  double geo_Kp{4.5};
  double geo_Kv{11.25};
  double geo_Kq{4.0};
  double geo_Kab{2.25};
  double geo_Kgb{1.0};
  double geo_abias_max{5.0};
  double geo_gbias_max{0.5};

  bool record_history{true};
};

struct FrameBreakdown
{
  double preprocess_ms{0.0};       // NaN removal + CropBox + Deskew + VoxelGrid
  double deskew_ms{0.0};           // IMU integration + per-point deskewing
  double voxel_ms{0.0};            // VoxelGrid downsampling
  double source_cov_ms{0.0};       // Source KD-tree + kNN covariance estimation
  double gicp_align_ms{0.0};       // Scan-to-submap GICP LM alignment
  double keyframe_submap_ms{0.0};  // Keyframe update + convex/concave hull + submap KD-tree
  double geo_observer_ms{0.0};     // Nonlinear geometric observer update
  double total_frame_ms{0.0};      // Total per-scan latency
  std::size_t raw_points{0};
  std::size_t filtered_points{0};
  std::size_t submap_points{0};
  std::size_t num_keyframes{0};
  bool converged{false};
};

}  // namespace dlio

POINT_CLOUD_REGISTER_POINT_STRUCT(
  dlio::Point, (float, x, x)(float, y, y)(float, z, z)(float, intensity, intensity)(
                 std::uint32_t, t, t)(float, time, time)(double, timestamp, timestamp))

typedef dlio::Point PointType;
