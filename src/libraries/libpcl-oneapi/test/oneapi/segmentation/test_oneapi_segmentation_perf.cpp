/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2010, Willow Garage, Inc.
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
 *   * Neither the name of Willow Garage, Inc. nor the names of its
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
 * $Id$
 *
 */

#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/sample_consensus/method_types.h>
#include <pcl/sample_consensus/model_types.h>
#include <pcl/segmentation/sac_segmentation.h>
#include <pcl/test/gtest.h>
#include <pcl/ModelCoefficients.h>
#include <pcl/pcl_config.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

#include <chrono>
#include <functional>
#include <iostream>
#include <mutex>

using namespace pcl::io;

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

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_(new pcl::PointCloud<pcl::PointXYZ>());

std::vector<std::string> default_input_file{"test59.pcd"};

// test dpcpp segmentation
///////////////////////////////////////////////////////////////////////////////////////////////////////
double
oneapi_SACSegmentation()
{
  std::cout << "PCL GPU" << std::endl;
  std::cout << "PCL Version:" << PCL_VERSION << std::endl;
  std::vector<double> total_time_usage;

  pcl::ModelCoefficients::Ptr coefficients(new pcl::ModelCoefficients);
  pcl::oneapi::PointIndicesDev::Ptr inliers(new pcl::oneapi::PointIndicesDev);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> cloud_dev(cloud_);

  // Create the segmentation object
  pcl::oneapi::SACSegmentation<pcl::PointXYZ> seg;
  seg.setOptimizeCoefficients(true);
  seg.setModelType(pcl::SACMODEL_PLANE);
  seg.setMethodType(pcl::SAC_RANSAC);
  seg.setMaxIterations(50);
  seg.setDistanceThreshold(0.01);
  seg.setInputCloud(cloud_dev.makeShared());
  seg.segment(*inliers, *coefficients);

  for (int i = 0; i < 10; i++) {
    auto t0 = get_time_point();
    // get segment coefficients
    seg.segment(*inliers, *coefficients);
    auto t1 = get_time_point();
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);
  }
  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  double avg_time_oneapi =
      (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);
  std::cout << std::endl << "average:" << avg_time_oneapi << std::endl;
  std::cerr << "cloud->size() = " << cloud_->size() << std::endl;
  std::cout << "inliers->size() = " << inliers->indices.size() << std::endl;
  std::cout << "Coefficients: " << coefficients->values[0] / coefficients->values[3]
            << ", " << coefficients->values[1] / coefficients->values[3] << ", "
            << coefficients->values[2] / coefficients->values[3] << ", "
            << coefficients->values[3] / coefficients->values[3] << std::endl;
  std::cout << std::endl;
  return avg_time_oneapi;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// test pcl segmentation
double
pclcpu_SACSegmentation()
{
  std::cout << "PCL CPU" << std::endl;
  std::cout << "PCL Version:" << PCL_VERSION << std::endl;
  std::vector<double> total_time_usage;

  pcl::ModelCoefficients::Ptr coefficients(new pcl::ModelCoefficients);
  pcl::PointIndices::Ptr inliers(new pcl::PointIndices);

  // Create the segmentation object
  pcl::SACSegmentation<pcl::PointXYZ> seg;
  seg.setOptimizeCoefficients(true);
  seg.setModelType(pcl::SACMODEL_PLANE);
  seg.setMethodType(pcl::SAC_RANSAC);
  seg.setMaxIterations(50);
  seg.setDistanceThreshold(0.01);
  seg.setInputCloud(cloud_);
  for (int i = 0; i < 10; i++) {
    auto t0 = get_time_point();
    seg.segment(*inliers, *coefficients);
    auto t1 = get_time_point();
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);
  }
  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  double avg_time_pclcpu =
      (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);
  std::cout << std::endl << "average:" << avg_time_pclcpu << std::endl;
  std::cerr << "cloud->size() = " << cloud_->size() << std::endl;
  std::cout << "inliers->size() = " << inliers->indices.size() << std::endl;
  std::cout << "Coefficients: " << coefficients->values[0] / coefficients->values[3]
            << ", " << coefficients->values[1] / coefficients->values[3] << ", "
            << coefficients->values[2] / coefficients->values[3] << ", "
            << coefficients->values[3] / coefficients->values[3] << std::endl;
  std::cout << std::endl;
  return avg_time_pclcpu;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// test performance
TEST(oneapi_SACSegmentation, testGPUPerf)
{
  double avg_time_pclcpu = pclcpu_SACSegmentation();
  double avg_time_oneapi = oneapi_SACSegmentation();
  double speedup = avg_time_pclcpu / avg_time_oneapi;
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
