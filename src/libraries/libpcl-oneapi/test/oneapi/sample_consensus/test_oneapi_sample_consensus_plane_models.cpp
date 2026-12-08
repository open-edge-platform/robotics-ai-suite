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

using namespace pcl;
using namespace pcl::io;
using namespace pcl::oneapi;

PointCloud<PointXYZ>::Ptr cloud_(new PointCloud<PointXYZ>());

std::vector<std::string> default_input_file{"sac_plane_test.pcd"};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void
SampleConsensusTest(float distanceThreshold, int maxIteration, float probability)
{
  pcl::oneapi::SampleConsensusModelPlane<PointXYZ>::Ptr gpu_model(
      new pcl::oneapi::SampleConsensusModelPlane<PointXYZ>(cloud_));
  pcl::oneapi::RandomSampleConsensus<PointXYZ> gpu_sac(gpu_model);
  gpu_sac.setProbability(probability);
  gpu_sac.setMaxIterations(maxIteration);
  gpu_sac.setDistanceThreshold(distanceThreshold);
  bool result = gpu_sac.computeModel();

  Eigen::VectorXf gpu_coeffs;
  gpu_sac.getModelCoefficients(gpu_coeffs);

  // PCL CPU
  pcl::SampleConsensusModelPlane<PointXYZ>::Ptr cpu_model(
      new pcl::SampleConsensusModelPlane<PointXYZ>(cloud_));
  pcl::RandomSampleConsensus<PointXYZ> cpu_sac(cpu_model);
  cpu_sac.setProbability(probability);
  cpu_sac.setMaxIterations(maxIteration);
  cpu_sac.setDistanceThreshold(distanceThreshold);
  result = cpu_sac.computeModel();

  Eigen::VectorXf cpu_coeffs;
  cpu_sac.getModelCoefficients(cpu_coeffs);

  const float tol = 1e-5f;
  EXPECT_NEAR(cpu_coeffs[0] / cpu_coeffs[3], gpu_coeffs[0] / gpu_coeffs[3], tol);
  EXPECT_NEAR(cpu_coeffs[1] / cpu_coeffs[3], gpu_coeffs[1] / gpu_coeffs[3], tol);
  EXPECT_NEAR(cpu_coeffs[2] / cpu_coeffs[3], gpu_coeffs[2] / gpu_coeffs[3], tol);
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_SampleConsensusModelPlane, RANSAC_minimum_iteration)
{
  float distanceThreshold = 0.01;
  float probability = 0.99;
  int maxIteration = 100;
  SampleConsensusTest(distanceThreshold, maxIteration, probability);
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_SampleConsensusModelPlane, RANSAC_optimum_iteration)
{
  float distanceThreshold = 0.03;
  float probability = 0.95;
  int maxIteration = 1000;
  SampleConsensusTest(distanceThreshold, maxIteration, probability);
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_SampleConsensusModelPlane, RANSAC_maximum_iteration)
{
  float distanceThreshold = 0.05;
  float probability = 0.91;
  int maxIteration = 10000;
  SampleConsensusTest(distanceThreshold, maxIteration, probability);
}

TEST(oneapi_SampleConsensusModelPlane, UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  auto cloud_dev =
      std::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>(cloud_, &caller_queue);
  auto model =
      std::make_shared<pcl::oneapi::SampleConsensusModelPlane<PointXYZ>>(cloud_dev);
  pcl::oneapi::RandomSampleConsensus<PointXYZ> ransac(model, 0.03);
  ransac.setMaxIterations(100);

  EXPECT_EQ(&model->getQueue(), &caller_queue);
  EXPECT_TRUE(ransac.computeModel());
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
    std::string in(argv[1]);
    if (in.find("gtest_filter") != std::string::npos) {
      pcd_0 = getAbsolutePath(default_input_file[0]);
    }
    else {
      pcd_0 = in;
    }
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
