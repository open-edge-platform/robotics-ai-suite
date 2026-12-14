/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Composable ROS 2 Direct LiDAR-Inertial Odometry Node    *
 *                                                         *
 ***********************************************************/

#include "dlio_ros2/dlio_odom_node.hpp"
#include "dlio_ros2/pointcloud_converter.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <vector>

#include <rclcpp_components/register_node_macro.hpp>
#if __has_include(<tf2/exceptions.hpp>)
#include <tf2/exceptions.hpp>
#else
#include <tf2/exceptions.h>
#endif

namespace dlio_ros2
{

namespace
{

std::string toLower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

dlio::BackendType parseBackend(const std::string & name)
{
  const std::string n = toLower(name);
  if (n == "oneapi_gpu" || n == "gpu") {
    return dlio::BackendType::OneApiGpu;
  }
  if (n == "oneapi_cpu") {
    return dlio::BackendType::OneApiCpu;
  }
  if (n == "cpu_openmp" || n == "cpu") {
    return dlio::BackendType::CpuOpenMP;
  }
  return dlio::BackendType::Auto;
}

bool parseSensorType(const std::string & name, dlio::LidarSensorType & out)
{
  const std::string n = toLower(name);
  if (n == "auto" || n.empty()) {
    return true;  // auto-detect
  }
  if (n == "ouster") {
    out = dlio::LidarSensorType::Ouster;
  } else if (n == "velodyne") {
    out = dlio::LidarSensorType::Velodyne;
  } else if (n == "hesai") {
    out = dlio::LidarSensorType::Hesai;
  } else if (n == "livox") {
    out = dlio::LidarSensorType::Livox;
  } else {
    out = dlio::LidarSensorType::Unknown;
  }
  return false;
}

dlio::Transform parseTransformParam(const std::vector<double> & t, const std::vector<double> & q)
{
  dlio::Transform tf;
  if (t.size() == 3) {
    tf.translation = {static_cast<float>(t[0]), static_cast<float>(t[1]), static_cast<float>(t[2])};
  }
  if (q.size() == 4) {
    // Parameter order: [x, y, z, w] (standard ROS convention)
    tf.rotation = {
      static_cast<float>(q[3]), static_cast<float>(q[0]), static_cast<float>(q[1]),
      static_cast<float>(q[2])};
  }
  return tf;
}

}  // namespace

DlioOdomNode::DlioOdomNode(const rclcpp::NodeOptions & options)
: rclcpp::Node("dlio_odom_node", options)
{
  declareParameters();
  const dlio::OdometryConfig config = loadConfigFromParameters();

  odom_ = std::make_unique<dlio::Odometry>(config);

  RCLCPP_INFO(
    get_logger(), "Initialized libdlio (oneAPI=%s, active_device='%s', num_threads=%d)",
    dlio::Odometry::hasOneApiSupport() ? "enabled" : "disabled", odom_->activeDeviceName().c_str(),
    config.num_threads);

  tf_buffer_ = std::make_unique<tf2_ros::Buffer>(get_clock());
  tf_listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_buffer_);
  tf_broadcaster_ = std::make_unique<tf2_ros::TransformBroadcaster>(*this);

  odom_pub_ = create_publisher<nav_msgs::msg::Odometry>("odom", rclcpp::QoS(50));
  deskewed_pub_ =
    create_publisher<sensor_msgs::msg::PointCloud2>("deskewed_points", rclcpp::SensorDataQoS());
  submap_pub_ = create_publisher<sensor_msgs::msg::PointCloud2>(
    "submap", rclcpp::QoS(1).transient_local().reliable());
  if (publish_path_) {
    path_pub_ = create_publisher<nav_msgs::msg::Path>("path", rclcpp::QoS(10));
    path_msg_.header.frame_id = odom_frame_;
  }

  imu_cb_group_ = create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);
  scan_cb_group_ = create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);

  rclcpp::SubscriptionOptions imu_opts;
  imu_opts.callback_group = imu_cb_group_;
  imu_sub_ = create_subscription<sensor_msgs::msg::Imu>(
    "imu", rclcpp::SensorDataQoS(),
    std::bind(&DlioOdomNode::imuCallback, this, std::placeholders::_1), imu_opts);

  rclcpp::SubscriptionOptions scan_opts;
  scan_opts.callback_group = scan_cb_group_;
  scan_sub_ = create_subscription<sensor_msgs::msg::PointCloud2>(
    "points", rclcpp::SensorDataQoS(),
    std::bind(&DlioOdomNode::scanCallback, this, std::placeholders::_1), scan_opts);

  reset_srv_ = create_service<std_srvs::srv::Trigger>(
    "reset",
    std::bind(
      &DlioOdomNode::resetServiceCallback, this, std::placeholders::_1, std::placeholders::_2));
}

DlioOdomNode::~DlioOdomNode()
{
  {
    std::lock_guard<std::mutex> lock(imu_sync_mtx_);
    shutting_down_ = true;
  }
  imu_sync_cv_.notify_all();
}

void DlioOdomNode::declareParameters()
{
  // Backend & threading
  declare_parameter<std::string>("backend", "auto");
  declare_parameter<int>("gpu_device_index", 0);
  declare_parameter<bool>("allow_cpu_fallback", true);
  declare_parameter<int>("num_threads", 2);
  declare_parameter<bool>("verbose", false);

  // Frames & TF
  declare_parameter<std::string>("odom_frame", "odom");
  declare_parameter<std::string>("base_frame", "base_link");
  declare_parameter<bool>("publish_tf", true);
  declare_parameter<bool>("publish_imu_odom", true);
  declare_parameter<bool>("publish_path", false);
  declare_parameter<int>("max_path_length", 2000);
  declare_parameter<bool>("lookup_tf_extrinsics", true);

  // Optional manual extrinsics (translation [x,y,z], quaternion [x,y,z,w])
  declare_parameter<std::vector<double>>("extrinsics.base_to_imu.translation", {0.0, 0.0, 0.0});
  declare_parameter<std::vector<double>>("extrinsics.base_to_imu.rotation", {0.0, 0.0, 0.0, 1.0});
  declare_parameter<std::vector<double>>("extrinsics.base_to_lidar.translation", {0.0, 0.0, 0.0});
  declare_parameter<std::vector<double>>("extrinsics.base_to_lidar.rotation", {0.0, 0.0, 0.0, 1.0});

  // Sensor & algorithm tuning
  declare_parameter<std::string>("sensor_type", "auto");
  declare_parameter<bool>("deskew", true);
  declare_parameter<bool>("enable_imu_lookahead", true);
  declare_parameter<double>("imu_lookahead_margin_ms", 5.0);
  declare_parameter<double>("imu_lookahead_timeout_ms", 150.0);
  declare_parameter<double>("gravity", 9.80665);
  declare_parameter<bool>("adaptive_params", true);
  declare_parameter<double>("crop_size", 1.0);
  declare_parameter<bool>("vf_use", true);
  declare_parameter<double>("vf_res", 0.25);

  declare_parameter<bool>("imu_calibrate", true);
  declare_parameter<bool>("calibrate_gyro", true);
  declare_parameter<bool>("calibrate_accel", true);
  declare_parameter<bool>("gravity_align", true);
  declare_parameter<double>("imu_calib_time", 3.0);
  declare_parameter<int>("imu_buffer_size", 5000);

  declare_parameter<double>("keyframe_thresh_dist", 1.0);
  declare_parameter<double>("keyframe_thresh_rot", 45.0);
  declare_parameter<int>("gicp_min_num_points", 64);
  declare_parameter<int>("gicp_k_correspondences", 20);
  declare_parameter<double>("gicp_max_corr_dist", 2.0);
  declare_parameter<int>("gicp_max_iter", 32);
}

dlio::OdometryConfig DlioOdomNode::loadConfigFromParameters()
{
  dlio::OdometryConfig cfg;

  cfg.backend = parseBackend(get_parameter("backend").as_string());
  cfg.gpu_device_index = get_parameter("gpu_device_index").as_int();
  cfg.allow_cpu_fallback = get_parameter("allow_cpu_fallback").as_bool();
  cfg.num_threads = get_parameter("num_threads").as_int();
  cfg.verbose = get_parameter("verbose").as_bool();

  odom_frame_ = get_parameter("odom_frame").as_string();
  base_frame_ = get_parameter("base_frame").as_string();
  publish_tf_ = get_parameter("publish_tf").as_bool();
  publish_imu_odom_ = get_parameter("publish_imu_odom").as_bool();
  publish_path_ = get_parameter("publish_path").as_bool();
  max_path_length_ =
    static_cast<std::size_t>(std::max<int64_t>(1, get_parameter("max_path_length").as_int()));
  lookup_tf_extrinsics_ = get_parameter("lookup_tf_extrinsics").as_bool();

  extrinsics_.base_to_imu = parseTransformParam(
    get_parameter("extrinsics.base_to_imu.translation").as_double_array(),
    get_parameter("extrinsics.base_to_imu.rotation").as_double_array());
  extrinsics_.base_to_lidar = parseTransformParam(
    get_parameter("extrinsics.base_to_lidar.translation").as_double_array(),
    get_parameter("extrinsics.base_to_lidar.rotation").as_double_array());
  cfg.extrinsics = extrinsics_;

  auto_detect_sensor_ = parseSensorType(get_parameter("sensor_type").as_string(), sensor_override_);

  cfg.deskew = get_parameter("deskew").as_bool();
  deskew_enabled_ = cfg.deskew;
  enable_imu_lookahead_ = get_parameter("enable_imu_lookahead").as_bool();
  imu_lookahead_margin_ms_ = std::max(0.0, get_parameter("imu_lookahead_margin_ms").as_double());
  imu_lookahead_timeout_ms_ = std::max(1.0, get_parameter("imu_lookahead_timeout_ms").as_double());
  cfg.gravity = get_parameter("gravity").as_double();
  cfg.adaptive_params = get_parameter("adaptive_params").as_bool();
  cfg.crop_size = get_parameter("crop_size").as_double();
  cfg.vf_use = get_parameter("vf_use").as_bool();
  cfg.vf_res = get_parameter("vf_res").as_double();

  cfg.imu_calibrate = get_parameter("imu_calibrate").as_bool();
  cfg.calibrate_gyro = get_parameter("calibrate_gyro").as_bool();
  cfg.calibrate_accel = get_parameter("calibrate_accel").as_bool();
  cfg.gravity_align = get_parameter("gravity_align").as_bool();
  cfg.imu_calib_time = get_parameter("imu_calib_time").as_double();
  cfg.imu_buffer_size = get_parameter("imu_buffer_size").as_int();

  cfg.keyframe_thresh_dist = get_parameter("keyframe_thresh_dist").as_double();
  cfg.keyframe_thresh_rot = get_parameter("keyframe_thresh_rot").as_double();
  cfg.gicp_min_num_points = get_parameter("gicp_min_num_points").as_int();
  cfg.gicp_k_correspondences = get_parameter("gicp_k_correspondences").as_int();
  cfg.gicp_max_corr_dist = get_parameter("gicp_max_corr_dist").as_double();
  cfg.gicp_max_iter = get_parameter("gicp_max_iter").as_int();

  cfg.record_trajectory = false;  // Keep core memory bounded
  return cfg;
}

void DlioOdomNode::maybeResolveTfExtrinsics(const std::string & sensor_frame, bool is_imu)
{
  if (!lookup_tf_extrinsics_ || sensor_frame.empty() || sensor_frame == base_frame_) {
    if (is_imu) {
      imu_extrinsics_resolved_.store(true);
    } else {
      lidar_extrinsics_resolved_.store(true);
    }
    return;
  }

  try {
    const auto tf_msg = tf_buffer_->lookupTransform(base_frame_, sensor_frame, tf2::TimePointZero);
    dlio::Transform tf;
    tf.translation = {
      static_cast<float>(tf_msg.transform.translation.x),
      static_cast<float>(tf_msg.transform.translation.y),
      static_cast<float>(tf_msg.transform.translation.z)};
    tf.rotation = {
      static_cast<float>(tf_msg.transform.rotation.w),
      static_cast<float>(tf_msg.transform.rotation.x),
      static_cast<float>(tf_msg.transform.rotation.y),
      static_cast<float>(tf_msg.transform.rotation.z)};

    std::lock_guard<std::mutex> lock(extrinsics_mtx_);
    if (is_imu) {
      extrinsics_.base_to_imu = tf;
      imu_extrinsics_resolved_.store(true);
    } else {
      extrinsics_.base_to_lidar = tf;
      lidar_extrinsics_resolved_.store(true);
    }
    odom_->setExtrinsics(extrinsics_);

    RCLCPP_INFO(
      get_logger(), "Resolved static TF extrinsics %s -> %s: t=[%.3f, %.3f, %.3f]",
      base_frame_.c_str(), sensor_frame.c_str(), tf.translation.x, tf.translation.y,
      tf.translation.z);
  } catch (const tf2::TransformException & ex) {
    RCLCPP_DEBUG_THROTTLE(
      get_logger(), *get_clock(), 2000, "Waiting for TF %s -> %s: %s", base_frame_.c_str(),
      sensor_frame.c_str(), ex.what());
  }
}

void DlioOdomNode::imuCallback(const sensor_msgs::msg::Imu::ConstSharedPtr & msg)
{
  if (!imu_extrinsics_resolved_.load()) {
    maybeResolveTfExtrinsics(msg->header.frame_id, true);
  }

  const rclcpp::Time stamp(msg->header.stamp);
  dlio::ImuSample sample;
  sample.timestamp = stamp.seconds();
  sample.angular_velocity = {
    static_cast<float>(msg->angular_velocity.x), static_cast<float>(msg->angular_velocity.y),
    static_cast<float>(msg->angular_velocity.z)};
  sample.linear_acceleration = {
    static_cast<float>(msg->linear_acceleration.x), static_cast<float>(msg->linear_acceleration.y),
    static_cast<float>(msg->linear_acceleration.z)};

  const dlio::OdometryState st = odom_->processImu(sample);
  {
    std::lock_guard<std::mutex> lock(imu_sync_mtx_);
    if (sample.timestamp > latest_imu_stamp_) {
      latest_imu_stamp_ = sample.timestamp;
    }
  }
  imu_sync_cv_.notify_all();

  if (publish_imu_odom_ && st.initialized) {
    publishOdometryAndTf(st, stamp);
  }
}

void DlioOdomNode::scanCallback(const sensor_msgs::msg::PointCloud2::ConstSharedPtr & msg)
{
  if (!lidar_extrinsics_resolved_.load()) {
    maybeResolveTfExtrinsics(msg->header.frame_id, false);
  }

  const rclcpp::Time stamp(msg->header.stamp);
  const auto converted = fromPointCloud2(*msg, sensor_override_, auto_detect_sensor_);
  if (converted.points.empty()) {
    return;
  }

  // Wait on this scan callback thread (without blocking IMU ingestion) until IMU samples
  // cover the full sweep duration for sweep-start-stamped sensors (Ouster/Velodyne/etc.).
  if (
    enable_imu_lookahead_ && deskew_enabled_ &&
    converted.detected_sensor != dlio::LidarSensorType::Unknown &&
    converted.sweep_duration_s > 0.0) {
    const double target_imu_stamp =
      stamp.seconds() + converted.sweep_duration_s + (imu_lookahead_margin_ms_ * 1e-3);
    const auto timeout = std::chrono::duration<double, std::milli>(imu_lookahead_timeout_ms_);
    std::unique_lock<std::mutex> lock(imu_sync_mtx_);
    imu_sync_cv_.wait_for(lock, timeout, [&]() {
      return shutting_down_ || !rclcpp::ok() || latest_imu_stamp_ >= target_imu_stamp;
    });
    if (shutting_down_ || !rclcpp::ok()) {
      return;
    }
  }

  const dlio::FrameTelemetry fb =
    odom_->processScan(stamp.seconds(), converted.points, converted.detected_sensor);

  const dlio::OdometryState st = odom_->state();
  if (st.initialized) {
    publishOdometryAndTf(st, stamp);
  }

  // Lazy host download from GPU only when downstream nodes are subscribed
  if (fb.converged && deskewed_pub_->get_subscription_count() > 0) {
    const auto deskewed = odom_->getDeskewedScan();
    if (!deskewed.empty()) {
      deskewed_pub_->publish(toPointCloud2(deskewed, odom_frame_, stamp));
    }
  }

  if (fb.keyframe_added && submap_pub_->get_subscription_count() > 0) {
    const auto submap = odom_->getSubmapPoints();
    if (!submap.empty()) {
      submap_pub_->publish(toPointCloud2(submap, odom_frame_, stamp));
    }
  }

  if (publish_path_ && fb.converged && path_pub_ && path_pub_->get_subscription_count() > 0) {
    std::lock_guard<std::mutex> lock(path_mtx_);
    geometry_msgs::msg::PoseStamped ps;
    ps.header.stamp = stamp;
    ps.header.frame_id = odom_frame_;
    ps.pose.position.x = st.pose.position.x;
    ps.pose.position.y = st.pose.position.y;
    ps.pose.position.z = st.pose.position.z;
    ps.pose.orientation.w = st.pose.orientation.w;
    ps.pose.orientation.x = st.pose.orientation.x;
    ps.pose.orientation.y = st.pose.orientation.y;
    ps.pose.orientation.z = st.pose.orientation.z;

    path_msg_.header.stamp = stamp;
    path_msg_.poses.push_back(std::move(ps));
    if (path_msg_.poses.size() > max_path_length_) {
      path_msg_.poses.erase(path_msg_.poses.begin());
    }
    path_pub_->publish(path_msg_);
  }
}

void DlioOdomNode::publishOdometryAndTf(
  const dlio::OdometryState & state, const rclcpp::Time & stamp)
{
  nav_msgs::msg::Odometry odom_msg;
  odom_msg.header.stamp = stamp;
  odom_msg.header.frame_id = odom_frame_;
  odom_msg.child_frame_id = base_frame_;

  odom_msg.pose.pose.position.x = state.pose.position.x;
  odom_msg.pose.pose.position.y = state.pose.position.y;
  odom_msg.pose.pose.position.z = state.pose.position.z;
  odom_msg.pose.pose.orientation.w = state.pose.orientation.w;
  odom_msg.pose.pose.orientation.x = state.pose.orientation.x;
  odom_msg.pose.pose.orientation.y = state.pose.orientation.y;
  odom_msg.pose.pose.orientation.z = state.pose.orientation.z;

  odom_msg.twist.twist.linear.x = state.linear_velocity_body.x;
  odom_msg.twist.twist.linear.y = state.linear_velocity_body.y;
  odom_msg.twist.twist.linear.z = state.linear_velocity_body.z;
  odom_msg.twist.twist.angular.x = state.angular_velocity_body.x;
  odom_msg.twist.twist.angular.y = state.angular_velocity_body.y;
  odom_msg.twist.twist.angular.z = state.angular_velocity_body.z;

  odom_pub_->publish(odom_msg);

  if (publish_tf_) {
    geometry_msgs::msg::TransformStamped tf_msg;
    tf_msg.header.stamp = stamp;
    tf_msg.header.frame_id = odom_frame_;
    tf_msg.child_frame_id = base_frame_;
    tf_msg.transform.translation.x = state.pose.position.x;
    tf_msg.transform.translation.y = state.pose.position.y;
    tf_msg.transform.translation.z = state.pose.position.z;
    tf_msg.transform.rotation.w = state.pose.orientation.w;
    tf_msg.transform.rotation.x = state.pose.orientation.x;
    tf_msg.transform.rotation.y = state.pose.orientation.y;
    tf_msg.transform.rotation.z = state.pose.orientation.z;
    tf_broadcaster_->sendTransform(tf_msg);
  }
}

void DlioOdomNode::resetServiceCallback(
  const std::shared_ptr<std_srvs::srv::Trigger::Request> /*req*/,
  std::shared_ptr<std_srvs::srv::Trigger::Response> res)
{
  odom_->reset();
  {
    std::lock_guard<std::mutex> lock(imu_sync_mtx_);
    latest_imu_stamp_ = 0.0;
  }
  {
    std::lock_guard<std::mutex> lock(path_mtx_);
    path_msg_.poses.clear();
  }
  res->success = true;
  res->message = "DLIO odometry state reset";
  RCLCPP_INFO(get_logger(), "DLIO odometry reset via service");
}

}  // namespace dlio_ros2

RCLCPP_COMPONENTS_REGISTER_NODE(dlio_ros2::DlioOdomNode)
