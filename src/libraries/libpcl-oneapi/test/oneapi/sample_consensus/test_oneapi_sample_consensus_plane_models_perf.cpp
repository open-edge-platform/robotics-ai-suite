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
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/sample_consensus/ransac.h>
#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/sample_consensus/ransac.h>
#include <pcl/sample_consensus/sac_model_plane.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

// Time usage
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

using namespace pcl;
using namespace pcl::io;
using namespace pcl::oneapi;

PointCloud<PointXYZ>::Ptr cloud_(new PointCloud<PointXYZ>());

std::vector<std::string> default_input_file{"test59.pcd"};

/////////////////////////////
// oneapi sample consensus //
/////////////////////////////
double
oneAPI_SampleConsensusModelPlane()
{
  std::cout << "PCL oneAPI" << std::endl;

  // Performance tests
  std::vector<double> total_time_usage;
  int loop_num = 10;
  for (int i = 0; i < loop_num; i++) {

    pcl::oneapi::SampleConsensusModelPlane<PointXYZ>::Ptr model(
        new pcl::oneapi::SampleConsensusModelPlane<PointXYZ>(cloud_));
    pcl::oneapi::RandomSampleConsensus<PointXYZ> sac(model, 0.03);
    sac.setMaxIterations(10000);
    sac.setDistanceThreshold(0.03);

    // Algorithm test begin
    auto t0 = get_time_point();
    bool result = sac.computeModel();
    if (result == false) {
      std::cout << "sac.computeModel() fails." << std::endl;
      return -1;
    }
    auto t1 = get_time_point();

    // Algorithm test end
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);

    if (i == (loop_num - 1)) { // the lastest loop
      pcl::Indices inliers;
      sac.getInliers(inliers);
      std::cout << "cloud size = " << cloud_->size() << std::endl;
      std::cout << "inliers size = " << inliers.size() << std::endl;
      Eigen::VectorXf coeffs_;
      sac.getModelCoefficients(coeffs_);
      std::cout << "Plane Model Coeffs = " << coeffs_[0] / coeffs_[3] << ", "
                << coeffs_[1] / coeffs_[3] << ", " << coeffs_[2] / coeffs_[3] << ", "
                << coeffs_[3] / coeffs_[3] << std::endl;
    }
  }

  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  std::cout << "oneAPI Time Cost Average: "
            << (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1)
            << " ms" << std::endl
            << std::endl;

  double average_time_oneapi =
      (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);
  return average_time_oneapi;
}

//////////////////////////////
// PCL CPU sample consensus //
//////////////////////////////
double
pclcpu_SampleConsensusModelPlane()
{
  std::cout << "PCL CPU" << std::endl;
  // Performance tests
  std::vector<double> total_time_usage;
  int loop_num = 10;
  for (int i = 0; i < loop_num; i++) {

    pcl::SampleConsensusModelPlane<PointXYZ>::Ptr model(
        new pcl::SampleConsensusModelPlane<PointXYZ>(cloud_));
    pcl::RandomSampleConsensus<PointXYZ> sac(model, 0.03);
    sac.setMaxIterations(10000);
    sac.setDistanceThreshold(0.03);

    // Algorithm test begin
    auto t0 = get_time_point();
    bool result = sac.computeModel();
    if (result == false) {
      std::cout << "sac.computeModel() fails." << std::endl;
      return -1;
    }
    auto t1 = get_time_point();

    // Algorithm test end
    auto time_usage = get_duration(t0, t1);
    total_time_usage.push_back(time_usage);

    if (i == (loop_num - 1)) { // the lastest loop
      pcl::Indices inliers;
      sac.getInliers(inliers);
      std::cout << "cloud size = " << cloud_->size() << std::endl;
      std::cout << "inliers size = " << inliers.size() << std::endl;
      Eigen::VectorXf coeffs_;
      sac.getModelCoefficients(coeffs_);
      std::cout << "Plane Model Coeffs = " << coeffs_[0] / coeffs_[3] << ", "
                << coeffs_[1] / coeffs_[3] << ", " << coeffs_[2] / coeffs_[3] << ", "
                << coeffs_[3] / coeffs_[3] << std::endl;
    }
  }

  double total = 0;
  for (auto t : total_time_usage)
    total += t * 1e3;
  std::cout << "PCL CPU Time Cost Average:"
            << (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1)
            << " ms" << std::endl
            << std::endl;

  double average_time_pclcpu =
      (total - total_time_usage[0] * 1e3) / (total_time_usage.size() - 1);
  return average_time_pclcpu;
}

///////////////////////
// Performance check //
///////////////////////
TEST(oneAPI_SampleConsensusModelPlane_RANSAC, testGPUPerf)
{
  double average_time_pclcpu = pclcpu_SampleConsensusModelPlane();
  double average_time_oneapi = oneAPI_SampleConsensusModelPlane();
  if (average_time_oneapi == -1) {
    FAIL();
  }
  double speedup = average_time_pclcpu / average_time_oneapi;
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
    std::cerr << "Failed to read test file. Check `test/oneAPI/test59.pcd` and pass "
                 "its path to the test."
              << std::endl;
    return (-1);
  }
  fromPCLPointCloud2(cloud_blob, *cloud_);

  // Run test
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
