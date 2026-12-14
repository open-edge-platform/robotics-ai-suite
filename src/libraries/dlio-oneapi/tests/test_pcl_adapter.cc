/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Unit tests for optional header-only PCL adapter         *
 *                                                         *
 ***********************************************************/

#include "dlio/adapters/pcl.hpp"

#include <gtest/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <cstdint>

namespace
{

struct CustomLidarPoint
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
  float intensity{0.0f};
  std::uint32_t t{0};
  float time{0.0f};
  double timestamp{0.0};
};

TEST(DlioPclAdapterTest, PointXYZRoundTrip)
{
  pcl::PointCloud<pcl::PointXYZ> cloud;
  cloud.push_back(pcl::PointXYZ(1.0f, 2.5f, -3.25f));
  cloud.push_back(pcl::PointXYZ(-4.0f, 0.5f, 6.0f));

  const auto pts = dlio::adapters::fromPclCloud(cloud);
  ASSERT_EQ(pts.size(), 2u);
  EXPECT_FLOAT_EQ(pts[0].x, 1.0f);
  EXPECT_FLOAT_EQ(pts[0].y, 2.5f);
  EXPECT_FLOAT_EQ(pts[0].z, -3.25f);
  EXPECT_FLOAT_EQ(pts[0].intensity, 0.0f);
  EXPECT_EQ(pts[0].t_ns, 0u);

  const auto back = dlio::adapters::toPclPointCloudXYZ(pts);
  ASSERT_EQ(back->size(), 2u);
  EXPECT_TRUE(back->is_dense);
  EXPECT_FLOAT_EQ(back->points[1].x, -4.0f);
  EXPECT_FLOAT_EQ(back->points[1].y, 0.5f);
  EXPECT_FLOAT_EQ(back->points[1].z, 6.0f);
}

TEST(DlioPclAdapterTest, PointXYZIRoundTrip)
{
  pcl::PointCloud<pcl::PointXYZI> cloud;
  pcl::PointXYZI p;
  p.x = 3.0f;
  p.y = -1.5f;
  p.z = 0.75f;
  p.intensity = 42.5f;
  cloud.push_back(p);

  const auto pts = dlio::adapters::fromPclCloud(cloud);
  ASSERT_EQ(pts.size(), 1u);
  EXPECT_FLOAT_EQ(pts[0].intensity, 42.5f);

  const auto back = dlio::adapters::toPclPointCloudXYZI(pts);
  ASSERT_EQ(back->size(), 1u);
  EXPECT_FLOAT_EQ(back->points[0].x, 3.0f);
  EXPECT_FLOAT_EQ(back->points[0].y, -1.5f);
  EXPECT_FLOAT_EQ(back->points[0].z, 0.75f);
  EXPECT_FLOAT_EQ(back->points[0].intensity, 42.5f);
}

TEST(DlioPclAdapterTest, CustomTimestampedPointFields)
{
  pcl::PointCloud<CustomLidarPoint> cloud;
  CustomLidarPoint p;
  p.x = 10.0f;
  p.y = 20.0f;
  p.z = 30.0f;
  p.intensity = 99.0f;
  p.t = 12345678u;
  p.time = 0.012345f;
  p.timestamp = 1700000000.125;
  cloud.push_back(p);

  const auto pts = dlio::adapters::fromPclCloud(cloud);
  ASSERT_EQ(pts.size(), 1u);
  EXPECT_FLOAT_EQ(pts[0].x, 10.0f);
  EXPECT_FLOAT_EQ(pts[0].y, 20.0f);
  EXPECT_FLOAT_EQ(pts[0].z, 30.0f);
  EXPECT_FLOAT_EQ(pts[0].intensity, 99.0f);
  EXPECT_EQ(pts[0].t_ns, 12345678u);
  EXPECT_FLOAT_EQ(pts[0].time_offset_s, 0.012345f);
  EXPECT_DOUBLE_EQ(pts[0].timestamp, 1700000000.125);
}

}  // namespace
