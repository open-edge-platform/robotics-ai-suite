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
#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/segmentation/sac_segmentation.h>
#include <pcl/test/gtest.h>

#include "../include/pcl/test/common.h"

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_(new pcl::PointCloud<pcl::PointXYZ>());
using namespace pcl::io;
using namespace pcl::oneapi;
std::vector<std::string> default_input_file{"sac_plane_test.pcd"};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void
Segment(float distanceThreshold, int maxIteration, float probability)
{
  std::vector<double> total_time_usage;
  pcl::ModelCoefficients::Ptr gpu_coeffs(new pcl::ModelCoefficients);
  pcl::oneapi::PointIndicesDev::Ptr gpu_inliers(new pcl::oneapi::PointIndicesDev);

  // create SACsegmentation object
  pcl::oneapi::SACSegmentation<pcl::PointXYZ> seg;
  seg.setOptimizeCoefficients(true);
  seg.setModelType(pcl::SACMODEL_PLANE);
  seg.setMethodType(pcl::SAC_RANSAC);
  seg.setProbability(probability);
  seg.setMaxIterations(maxIteration);
  seg.setDistanceThreshold(distanceThreshold);
  seg.setInputCloud(cloud_);
  seg.segment(*gpu_inliers, *gpu_coeffs);

  // CPU PCL segmentation
  pcl::ModelCoefficients::Ptr cpu_coeffs(new pcl::ModelCoefficients);
  pcl::PointIndices::Ptr inliers(new pcl::PointIndices);
  pcl::SACSegmentation<pcl::PointXYZ> cpu_seg;
  cpu_seg.setOptimizeCoefficients(true);
  cpu_seg.setModelType(pcl::SACMODEL_PLANE);
  cpu_seg.setMethodType(pcl::SAC_RANSAC);
  cpu_seg.setProbability(probability);
  cpu_seg.setMaxIterations(maxIteration);
  cpu_seg.setDistanceThreshold(distanceThreshold);
  cpu_seg.setInputCloud(cloud_);
  cpu_seg.segment(*inliers, *cpu_coeffs);

  // coefficient
  const float tol = 1e-2f;
  EXPECT_NEAR(cpu_coeffs->values[0] / cpu_coeffs->values[3],
              gpu_coeffs->values[0] / gpu_coeffs->values[3],
              tol);
  EXPECT_NEAR(cpu_coeffs->values[1] / cpu_coeffs->values[3],
              gpu_coeffs->values[1] / gpu_coeffs->values[3],
              tol);
  EXPECT_NEAR(cpu_coeffs->values[2] / cpu_coeffs->values[3],
              gpu_coeffs->values[2] / gpu_coeffs->values[3],
              tol);
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_PCLCPU_SACSegmentation, CompareResults_minimum_iteration)
{
  float distanceThreshold = 0.01;
  float probability = 0.99;
  int maxIteration = 100;
  Segment(distanceThreshold, maxIteration, probability);
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_PCLCPU_SACSegmentation, CompareResults_optimum_iteration)
{
  float distanceThreshold = 0.03;
  float probability = 0.95;
  int maxIteration = 1000;
  Segment(distanceThreshold, maxIteration, probability);
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_PCLCPU_SACSegmentation, CompareResults_maximum_itertaion)
{
  float distanceThreshold = 0.05;
  float probability = 0.91;
  int maxIteration = 10000;
  Segment(distanceThreshold, maxIteration, probability);
}

TEST(oneapi_PCLCPU_SACSegmentation, UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setQueue(caller_queue);
  segmentation.setModelType(pcl::SACMODEL_PLANE);
  segmentation.setDistanceThreshold(0.03);
  segmentation.setMaxIterations(100);
  segmentation.setInputCloud(cloud_);

  pcl::oneapi::PointIndicesDev inliers;
  pcl::ModelCoefficients coefficients;
  segmentation.segment(inliers, coefficients);

  ASSERT_TRUE(segmentation.getModel());
  EXPECT_EQ(&segmentation.getQueue(), &caller_queue);
  EXPECT_EQ(&segmentation.getModel()->getQueue(), &caller_queue);
  EXPECT_EQ(&inliers.indices.getQueue(), &caller_queue);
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
