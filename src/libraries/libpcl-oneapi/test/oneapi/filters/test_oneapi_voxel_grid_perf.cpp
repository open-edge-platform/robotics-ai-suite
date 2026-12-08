/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
 *  Copyright (c) 2014-, Open Perception, Inc.
 *
 *  All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of the copyright holder(s) nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 */
#include <pcl/filters/voxel_grid.h>
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

#include <chrono>

using time_point = decltype(std::chrono::steady_clock::now());
static inline time_point
get_time_point()
{
  return std::chrono::steady_clock::now();
}
static inline double
get_duration(const time_point& from, const time_point& to)
{
  return std::chrono::duration_cast<std::chrono::duration<double>>(to - from).count();
}

using pcl::PointCloud;
using pcl::PointXYZ;
using namespace pcl::io;
using namespace pcl::oneapi;

PointCloud<PointXYZ>::Ptr cloud_(new PointCloud<PointXYZ>());
PointCloud<PointXYZ>::Ptr cloud_filtered(new PointCloud<PointXYZ>());
PointCloudDev<PointXYZ>::Ptr cloud_filtered_oneapi(new PointCloudDev<PointXYZ>());
const float leafsize = 0.005f;

std::vector<std::string> default_input_file{"table_scene_lms400.pcd"};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
double
oneapi_filters_voxelgrid()
{
  /////////////
  // PCL GPU //
  /////////////

  pcl::oneapi::VoxelGrid<PointXYZ> vg;
  vg.setInputCloud(cloud_);
  vg.setLeafSize(leafsize, leafsize, leafsize);
  vg.filter(*cloud_filtered_oneapi);

  // Performance test
  int num = 10;
  std::vector<double> total_time_usage;
  for (int i = 0; i < num; i++) {
    auto t0 = get_time_point();
    vg.filter(*cloud_filtered_oneapi);
    auto t1 = get_time_point();
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);
  }
  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  double avg_time = (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);

  std::cout << std::endl << "gpu average: " << avg_time << " ms" << std::endl;
  std::cout << "gpu   , input  point cloud size: " << cloud_->size() << std::endl;
  std::cout << "gpu   , output point cloud size: " << cloud_filtered_oneapi->size()
            << std::endl;
  return avg_time;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
double
pclcpu_filters_voxelgrid()
{
  /////////////
  // PCL CPU //
  /////////////

  pcl::VoxelGrid<PointXYZ> vg;
  vg.setInputCloud(cloud_);
  vg.setLeafSize(leafsize, leafsize, leafsize);
  vg.filter(*cloud_filtered);

  // Performance test
  int num = 10;
  std::vector<double> total_time_usage;
  for (int i = 0; i < num; i++) {
    auto t0 = get_time_point();
    vg.filter(*cloud_filtered);
    auto t1 = get_time_point();
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);
  }
  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  double avg_time = (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);

  std::cout << std::endl << "cpu average: " << avg_time << " ms" << std::endl;
  std::cout << "cpu   , input  point cloud size: " << cloud_->size() << std::endl;
  std::cout << "cpu   , output point cloud size: " << cloud_filtered->size()
            << std::endl;
  return avg_time;
}

TEST(oneapi_filters_perf, VoxelGrid)
{
  double avg_time_pclcpu = pclcpu_filters_voxelgrid();
  double avg_time_oneapi = oneapi_filters_voxelgrid();
  double speedup = avg_time_pclcpu / avg_time_oneapi;
  std::cout << "speedup = " << speedup << std::endl;
  EXPECT_GE(speedup, 2);
}

int
main(int argc, char** argv)
{
  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";
  std::string pcd_0;

  if (argc == 2) {
    pcd_0 = argv[1];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
  }

  // Load a standard PCD file from disk
  pcl::PCLPointCloud2 cloud_blob;
  if (loadPCDFile(pcd_0, cloud_blob) < 0) {
    std::cerr << "Failed to read test file " << pcd_0 << std::endl;
    return (-1);
  }
  fromPCLPointCloud2(cloud_blob, *cloud_);

  // Run test
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
