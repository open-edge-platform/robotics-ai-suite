/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Unit tests for zero-PCL PointCloud2 <-> LidarPoint      *
 *                                                         *
 ***********************************************************/

#include "dlio_ros2/pointcloud_converter.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace
{

sensor_msgs::msg::PointField makeField(
  const std::string & name, std::uint32_t offset, std::uint8_t datatype)
{
  sensor_msgs::msg::PointField f;
  f.name = name;
  f.offset = offset;
  f.datatype = datatype;
  f.count = 1;
  return f;
}

TEST(PointCloudConverterTest, AutoDetectsOusterFields)
{
  using PF = sensor_msgs::msg::PointField;
  sensor_msgs::msg::PointCloud2 msg;
  msg.height = 1;
  msg.width = 2;
  msg.point_step = 20;
  msg.row_step = 40;
  msg.fields = {
    makeField("x", 0, PF::FLOAT32), makeField("y", 4, PF::FLOAT32),
    makeField("z", 8, PF::FLOAT32), makeField("intensity", 12, PF::FLOAT32),
    makeField("t", 16, PF::UINT32),
  };
  msg.data.resize(40);

  auto write_pt = [&](std::size_t idx, float x, float y, float z, float inten, std::uint32_t t) {
    std::uint8_t * p = msg.data.data() + idx * 20;
    std::memcpy(p + 0, &x, 4);
    std::memcpy(p + 4, &y, 4);
    std::memcpy(p + 8, &z, 4);
    std::memcpy(p + 12, &inten, 4);
    std::memcpy(p + 16, &t, 4);
  };

  write_pt(0, 1.0f, 2.0f, 3.0f, 50.0f, 1000000u);
  write_pt(1, -4.0f, 5.5f, 0.25f, 80.0f, 2500000u);

  const auto out = dlio_ros2::fromPointCloud2(msg);
  EXPECT_EQ(out.detected_sensor, dlio::LidarSensorType::Ouster);
  EXPECT_NEAR(out.sweep_duration_s, 0.0025, 1e-6);
  ASSERT_EQ(out.points.size(), 2u);
  EXPECT_FLOAT_EQ(out.points[0].x, 1.0f);
  EXPECT_FLOAT_EQ(out.points[0].intensity, 50.0f);
  EXPECT_EQ(out.points[0].t_ns, 1000000u);
  EXPECT_EQ(out.points[1].t_ns, 2500000u);
}

TEST(PointCloudConverterTest, AutoDetectsVelodyneAndUnknownAndRoundTrip)
{
  using PF = sensor_msgs::msg::PointField;

  // Velodyne with float32 `time`
  sensor_msgs::msg::PointCloud2 velo;
  velo.height = 1;
  velo.width = 1;
  velo.point_step = 16;
  velo.row_step = 16;
  velo.fields = {
    makeField("x", 0, PF::FLOAT32),
    makeField("y", 4, PF::FLOAT32),
    makeField("z", 8, PF::FLOAT32),
    makeField("time", 12, PF::FLOAT32),
  };
  velo.data.resize(16);
  const float vals[4] = {2.0f, -1.0f, 0.5f, 0.042f};
  std::memcpy(velo.data.data(), vals, sizeof(vals));

  const auto v_out = dlio_ros2::fromPointCloud2(velo);
  EXPECT_EQ(v_out.detected_sensor, dlio::LidarSensorType::Velodyne);
  EXPECT_NEAR(v_out.sweep_duration_s, 0.042, 1e-5);
  ASSERT_EQ(v_out.points.size(), 1u);
  EXPECT_FLOAT_EQ(v_out.points[0].time_offset_s, 0.042f);

  // Round-trip via toPointCloud2 (produces XYZI without timestamps -> Unknown)
  const auto pc2 = dlio_ros2::toPointCloud2(v_out.points, "odom", rclcpp::Time(123, 456));
  EXPECT_EQ(pc2.header.frame_id, "odom");
  EXPECT_EQ(pc2.width, 1u);

  const auto back = dlio_ros2::fromPointCloud2(pc2);
  EXPECT_EQ(back.detected_sensor, dlio::LidarSensorType::Unknown);
  EXPECT_DOUBLE_EQ(back.sweep_duration_s, 0.0);
  ASSERT_EQ(back.points.size(), 1u);
  EXPECT_FLOAT_EQ(back.points[0].x, 2.0f);
  EXPECT_FLOAT_EQ(back.points[0].y, -1.0f);
  EXPECT_FLOAT_EQ(back.points[0].z, 0.5f);
}

}  // namespace
