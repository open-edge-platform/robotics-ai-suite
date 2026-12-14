/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Zero-PCL ROS 2 PointCloud2 <-> dlio::LidarPoint bridge  *
 *                                                         *
 ***********************************************************/

#include "dlio_ros2/pointcloud_converter.hpp"

#include <cstdint>
#include <cstring>

namespace dlio_ros2
{

namespace
{

template <typename T>
inline T readField(const std::uint8_t * ptr)
{
  T val{};
  std::memcpy(&val, ptr, sizeof(T));
  return val;
}

inline float readFloatField(const std::uint8_t * ptr, std::uint8_t datatype)
{
  using PF = sensor_msgs::msg::PointField;
  switch (datatype) {
    case PF::FLOAT32:
      return readField<float>(ptr);
    case PF::FLOAT64:
      return static_cast<float>(readField<double>(ptr));
    case PF::UINT16:
      return static_cast<float>(readField<std::uint16_t>(ptr));
    case PF::UINT8:
      return static_cast<float>(readField<std::uint8_t>(ptr));
    case PF::INT16:
      return static_cast<float>(readField<std::int16_t>(ptr));
    case PF::UINT32:
      return static_cast<float>(readField<std::uint32_t>(ptr));
    default:
      return 0.0f;
  }
}

}  // namespace

ConvertedScan fromPointCloud2(
  const sensor_msgs::msg::PointCloud2 & msg, dlio::LidarSensorType sensor_override,
  bool auto_detect_sensor)
{
  ConvertedScan result;
  result.detected_sensor = sensor_override;

  const std::size_t num_points =
    static_cast<std::size_t>(msg.width) * static_cast<std::size_t>(msg.height);
  if (num_points == 0 || msg.point_step == 0 || msg.data.empty()) {
    return result;
  }

  int x_off = -1, y_off = -1, z_off = -1;
  int intensity_off = -1;
  std::uint8_t intensity_type = 0;

  int t_off = -1;
  std::uint8_t t_type = 0;
  int time_off = -1;
  std::uint8_t time_type = 0;
  int timestamp_off = -1;
  std::uint8_t timestamp_type = 0;
  int offset_time_off = -1;
  std::uint8_t offset_time_type = 0;

  for (const auto & f : msg.fields) {
    const int off = static_cast<int>(f.offset);
    if (f.name == "x") {
      x_off = off;
    } else if (f.name == "y") {
      y_off = off;
    } else if (f.name == "z") {
      z_off = off;
    } else if (f.name == "intensity") {
      intensity_off = off;
      intensity_type = f.datatype;
    } else if (f.name == "t") {
      t_off = off;
      t_type = f.datatype;
    } else if (f.name == "time") {
      time_off = off;
      time_type = f.datatype;
    } else if (f.name == "timestamp") {
      timestamp_off = off;
      timestamp_type = f.datatype;
    } else if (f.name == "offset_time") {
      offset_time_off = off;
      offset_time_type = f.datatype;
    }
  }

  if (x_off < 0 || y_off < 0 || z_off < 0) {
    return result;
  }

  if (auto_detect_sensor) {
    if (t_off >= 0) {
      result.detected_sensor = dlio::LidarSensorType::Ouster;
    } else if (time_off >= 0) {
      result.detected_sensor = dlio::LidarSensorType::Velodyne;
    } else if (timestamp_off >= 0) {
      result.detected_sensor = dlio::LidarSensorType::Hesai;
    } else if (offset_time_off >= 0) {
      result.detected_sensor = dlio::LidarSensorType::Livox;
    } else {
      result.detected_sensor = dlio::LidarSensorType::Unknown;
    }
  }

  const std::size_t max_safe_points = msg.data.size() / static_cast<std::size_t>(msg.point_step);
  const std::size_t count = (num_points < max_safe_points) ? num_points : max_safe_points;
  result.points.resize(count);

  const std::uint8_t * base = msg.data.data();
  const std::size_t step = static_cast<std::size_t>(msg.point_step);

  using PF = sensor_msgs::msg::PointField;

  double min_abs_ts = 0.0;
  double max_abs_ts = 0.0;
  bool has_abs_ts = false;
  double max_rel_s = 0.0;

  for (std::size_t i = 0; i < count; ++i) {
    const std::uint8_t * p = base + i * step;
    auto & dst = result.points[i];

    dst.x = readField<float>(p + x_off);
    dst.y = readField<float>(p + y_off);
    dst.z = readField<float>(p + z_off);

    if (intensity_off >= 0) {
      dst.intensity = readFloatField(p + intensity_off, intensity_type);
    }

    if (t_off >= 0) {
      if (t_type == PF::UINT32) {
        dst.t_ns = readField<std::uint32_t>(p + t_off);
      } else if (t_type == PF::FLOAT32) {
        dst.t_ns = static_cast<std::uint32_t>(readField<float>(p + t_off));
      }
      const double rel_s = static_cast<double>(dst.t_ns) * 1e-9;
      if (rel_s > max_rel_s && rel_s < 1.0) {
        max_rel_s = rel_s;
      }
    }

    if (time_off >= 0) {
      dst.time_offset_s = readFloatField(p + time_off, time_type);
      const double rel_s = static_cast<double>(dst.time_offset_s);
      if (rel_s > max_rel_s && rel_s < 1.0) {
        max_rel_s = rel_s;
      }
    }

    if (timestamp_off >= 0) {
      if (timestamp_type == PF::FLOAT64) {
        dst.timestamp = readField<double>(p + timestamp_off);
      } else if (timestamp_type == PF::FLOAT32) {
        dst.timestamp = static_cast<double>(readField<float>(p + timestamp_off));
      } else if (timestamp_type == PF::UINT32) {
        dst.timestamp = static_cast<double>(readField<std::uint32_t>(p + timestamp_off));
      }
      if (!has_abs_ts) {
        min_abs_ts = max_abs_ts = dst.timestamp;
        has_abs_ts = true;
      } else {
        if (dst.timestamp < min_abs_ts) {
          min_abs_ts = dst.timestamp;
        }
        if (dst.timestamp > max_abs_ts) {
          max_abs_ts = dst.timestamp;
        }
      }
    } else if (offset_time_off >= 0) {
      if (offset_time_type == PF::UINT32) {
        dst.timestamp = static_cast<double>(readField<std::uint32_t>(p + offset_time_off));
      } else if (offset_time_type == PF::FLOAT32) {
        dst.timestamp = static_cast<double>(readField<float>(p + offset_time_off));
      }
      const double rel_s = dst.timestamp * 1e-9;
      if (rel_s > max_rel_s && rel_s < 1.0) {
        max_rel_s = rel_s;
      }
    }
  }

  if (max_rel_s > 0.0) {
    result.sweep_duration_s = max_rel_s;
  } else if (has_abs_ts && max_abs_ts > min_abs_ts) {
    const double span = max_abs_ts - min_abs_ts;
    if (span < 1.0) {
      result.sweep_duration_s = span;
    }
  }

  return result;
}

sensor_msgs::msg::PointCloud2 toPointCloud2(
  const std::vector<dlio::LidarPoint> & points, const std::string & frame_id,
  const rclcpp::Time & stamp)
{
  sensor_msgs::msg::PointCloud2 msg;
  msg.header.frame_id = frame_id;
  msg.header.stamp = stamp;
  msg.height = 1;
  msg.width = static_cast<std::uint32_t>(points.size());
  msg.is_bigendian = false;
  msg.is_dense = true;
  msg.point_step = 16;  // 4 x float32 (x, y, z, intensity)
  msg.row_step = msg.point_step * msg.width;

  msg.fields.resize(4);
  const char * names[4] = {"x", "y", "z", "intensity"};
  for (std::uint32_t i = 0; i < 4; ++i) {
    msg.fields[i].name = names[i];
    msg.fields[i].offset = i * 4u;
    msg.fields[i].datatype = sensor_msgs::msg::PointField::FLOAT32;
    msg.fields[i].count = 1;
  }

  msg.data.resize(static_cast<std::size_t>(msg.row_step));
  std::uint8_t * dst = msg.data.data();
  for (std::size_t i = 0; i < points.size(); ++i) {
    const float vals[4] = {points[i].x, points[i].y, points[i].z, points[i].intensity};
    std::memcpy(dst + i * 16u, vals, sizeof(vals));
  }

  return msg;
}

}  // namespace dlio_ros2
