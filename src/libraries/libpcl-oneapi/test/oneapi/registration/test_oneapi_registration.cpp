/*
 * Copyright (c) 2021 Intel Corporation. All Rights Reserved
 * Software License Agreement (BSD License)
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
 * $Id$
 *
 */

#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/registration/icp.h>
#include <pcl/registration/icp.h>
#include <pcl/registration/registration.h>
#include <pcl/test/gtest.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

#include <random>

using namespace pcl;
using namespace pcl::io;

std::vector<std::string> default_input_file{"test_P.pcd", "test_Q.pcd"};

PointCloud<PointXYZ> cloud_source, cloud_target;

void
print4x4TransformMatrix(const Eigen::Matrix4f& matrix)
{
  printf("Transform matrix :\n");
  printf(" | %f %f %f %f | \n", matrix(0, 0), matrix(0, 1), matrix(0, 2), matrix(0, 3));
  printf(" | %f %f %f %f | \n", matrix(1, 0), matrix(1, 1), matrix(1, 2), matrix(1, 3));
  printf(" | %f %f %f %f | \n", matrix(2, 0), matrix(2, 1), matrix(2, 2), matrix(2, 3));
  printf(" | %f %f %f %f | \n", matrix(3, 0), matrix(3, 1), matrix(3, 2), matrix(3, 3));
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// This test if the ICP algorithm can successfully find the transformation of a cloud
// that has been moved 0.7 in x direction. It indirectly test the KDTree doesn't get an
// empty input cloud, see #3624 It is more or less a copy of
// https://github.com/PointCloudLibrary/pcl/blob/cc7fe363c6463a0abc617b1e17e94ab4bd4169ef/doc/tutorials/content/sources/iterative_closest_point/iterative_closest_point.cpp
TEST(PCL, ICP_translated)
{
  std::mt19937 gen(10);
  std::uniform_real_distribution<> dis(-5.0, 5.0);

  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_in(
      new pcl::PointCloud<pcl::PointXYZ>(5, 1));
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_out(new pcl::PointCloud<pcl::PointXYZ>);

  // Fill in the CloudIn data
  for (auto& point : *cloud_in) {
    point.x = dis(gen);
    point.y = dis(gen);
    point.z = dis(gen);
  }

  *cloud_out = *cloud_in;

  for (auto& point : *cloud_out)
    point.x += 0.7f;

  pcl::oneapi::IterativeClosestPoint<pcl::PointXYZ, pcl::PointXYZ> icp;
  icp.setInputSource(cloud_in);
  icp.setInputTarget(cloud_out);

  pcl::PointCloud<pcl::PointXYZ> Final;
  icp.align(Final);

  // Check that we have sucessfully converged
  ASSERT_TRUE(icp.hasConverged());

  // Test that the fitness score is below acceptable threshold
  EXPECT_LT(icp.getFitnessScore(), 1e-6);

  // Ensure that the translation found is within acceptable threshold.
  EXPECT_NEAR(icp.getFinalTransformation()(0, 3), 0.7, 2e-3);
  EXPECT_NEAR(icp.getFinalTransformation()(1, 3), 0.0, 2e-3);
  EXPECT_NEAR(icp.getFinalTransformation()(2, 3), 0.0, 2e-3);
}

TEST(PCL, IterativeClosestPointUsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  auto source = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>(5, 1);
  auto target = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>(*source);

  pcl::oneapi::IterativeClosestPoint<pcl::PointXYZ, pcl::PointXYZ> icp;
  icp.setQueue(caller_queue);
  icp.setInputSource(source);
  icp.setInputTarget(target);
  pcl::PointCloud<pcl::PointXYZ> output;
  icp.align(output);

  EXPECT_EQ(&icp.getQueue(), &caller_queue);
  EXPECT_EQ(&icp.getSearchMethodTarget()->getQueue(), &caller_queue);
}

TEST(PCL, IterativeClosestPointDPCPP)
{
  PointCloud<PointXYZ> cloud_reg;
  pcl::oneapi::IterativeClosestPoint<PointXYZ, PointXYZ> reg;
  PointCloud<PointXYZ>::Ptr source(cloud_source.makeShared());

  reg.setMaximumIterations(20);
  reg.setTransformationEpsilon(1e-12);
  reg.setMaxCorrespondenceDistance(2);
  reg.setInputSource(source);
  reg.setInputTarget(cloud_target.makeShared());

  // Register
  reg.align(cloud_reg); // point cloud output of alignment i.e source cloud after
                        // transformation is applied.

  EXPECT_EQ(cloud_reg.size(), cloud_source.size());

  Eigen::Matrix4f transformation = reg.getFinalTransformation();
  print4x4TransformMatrix(transformation);

  PointCloud<PointXYZ> cloud_reg_serial;
  pcl::IterativeClosestPoint<PointXYZ, PointXYZ> reg_serial;
  reg_serial.setMaximumIterations(20);
  reg_serial.setTransformationEpsilon(1e-12);
  reg_serial.setMaxCorrespondenceDistance(2);
  reg_serial.setInputSource(source);
  reg_serial.setInputTarget(cloud_target.makeShared());

  // Register
  reg_serial.align(cloud_reg_serial);
  EXPECT_EQ(cloud_reg_serial.size(), cloud_source.size());

  Eigen::Matrix4f transformation_ser = reg_serial.getFinalTransformation();

  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 4; j++) {
      EXPECT_NEAR(transformation(i, j), transformation_ser(i, j), 1e-3);
    }
  }

  for (int i = 0; i < 4; i++) {
    EXPECT_EQ(transformation(3, i), transformation_ser(3, i));
  }

  EXPECT_NEAR(reg.getFitnessScore(), reg_serial.getFitnessScore(), 1e-3);
}

TEST(PCL, IterativeClosestPointReciprocalDPCPPUnsupported)
{
  PointCloud<PointXYZ> cloud_reg;
  pcl::oneapi::IterativeClosestPoint<PointXYZ, PointXYZ> reg;
  PointCloud<PointXYZ>::Ptr source(cloud_source.makeShared());

  reg.setUseReciprocalCorrespondences(true);
  reg.setMaximumIterations(20);
  reg.setTransformationEpsilon(1e-12);
  reg.setMaxCorrespondenceDistance(2);
  reg.setInputSource(source);
  reg.setInputTarget(cloud_target.makeShared());

  // Register
  EXPECT_THROW(reg.align(cloud_reg),
               std::runtime_error); // point cloud output of alignment i.e source cloud
                                    // after transformation is applied.
}

/* ---[ */
int
main(int argc, char** argv)
{
  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";

  std::string pcd_0, pcd_1;

  if (argc == 3) {
    pcd_0 = argv[1];
    pcd_1 = argv[2];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
    pcd_1 = getAbsolutePath(default_input_file[1]);
  }

  // Input
  if (loadPCDFile(pcd_0, cloud_source) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_P.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }
  if (loadPCDFile(pcd_1, cloud_target) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_Q.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
