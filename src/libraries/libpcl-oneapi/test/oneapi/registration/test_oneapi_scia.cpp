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
#include <pcl/oneapi/registration/ia_ransac.h>
#include <pcl/registration/ia_ransac.h>
#include <pcl/test/gtest.h>

#include "../include/pcl/test/common.h"

using namespace pcl;
using namespace pcl::io;

PointCloud<PointXYZ> cloud_source, cloud_target;
PointCloud<FPFHSignature33> FPFH_cloud_source, FPFH_cloud_target;
constexpr float SACdismin = 0.02f;
constexpr int SCANum = 20;
constexpr int SCAradomn = 100;
pcl::oneapi::SampleConsensusInitialAlignment<PointXYZ, PointXYZ, FPFHSignature33> scia;
pcl::SampleConsensusInitialAlignment<PointXYZ, PointXYZ, FPFHSignature33> scia_serial;
PointCloud<PointXYZ> cloud_result, cloud_result_serial;
Eigen::Matrix4f sac_trans, sac_trans_serial;

std::vector<std::string> default_input_file{"scia_source.pcd",
                                            "scia_target.pcd",
                                            "scia_source_fpfh33.pcd",
                                            "scia_target_fpfh33.pcd"};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(PCL, SampleConsensusInitialAlignment_DPCPP_CPU)
{
  // DPCPP
  srand(1);
  scia.setInputSource(cloud_source.makeShared());
  scia.setInputTarget(cloud_target.makeShared());
  scia.setSourceFeatures(FPFH_cloud_source.makeShared());
  scia.setTargetFeatures(FPFH_cloud_target.makeShared());
  scia.setMinSampleDistance(SACdismin);
  scia.setNumberOfSamples(SCANum);
  scia.setCorrespondenceRandomness(SCAradomn);
  scia.align(cloud_result);
  sac_trans = scia.getFinalTransformation();

  // PCL CPU
  srand(1);
  scia_serial.setInputSource(cloud_source.makeShared());
  scia_serial.setInputTarget(cloud_target.makeShared());
  scia_serial.setSourceFeatures(FPFH_cloud_source.makeShared());
  scia_serial.setTargetFeatures(FPFH_cloud_target.makeShared());
  scia_serial.setMinSampleDistance(SACdismin);
  scia_serial.setNumberOfSamples(SCANum);
  scia_serial.setCorrespondenceRandomness(SCAradomn);
  scia_serial.align(cloud_result);
  sac_trans_serial = scia_serial.getFinalTransformation();

  // Compare Results
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 4; j++) {
      EXPECT_NEAR(sac_trans(i, j), sac_trans_serial(i, j), 1e-3);
    }
  }
  std::cout << "Transformation Matrix 4x4 check pass." << std::endl;
}

TEST(PCL, SampleConsensusInitialAlignmentUsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::SampleConsensusInitialAlignment<PointXYZ, PointXYZ, FPFHSignature33>
      alignment;
  alignment.setQueue(caller_queue);
  alignment.setInputSource(cloud_source.makeShared());
  alignment.setInputTarget(cloud_target.makeShared());
  alignment.setSourceFeatures(FPFH_cloud_source.makeShared());
  alignment.setTargetFeatures(FPFH_cloud_target.makeShared());
  alignment.setMinSampleDistance(SACdismin);
  alignment.setNumberOfSamples(SCANum);
  alignment.setCorrespondenceRandomness(SCAradomn);

  PointCloud<PointXYZ> output;
  alignment.align(output);

  EXPECT_EQ(&alignment.getQueue(), &caller_queue);
  EXPECT_EQ(&alignment.getSearchMethodTarget()->getQueue(), &caller_queue);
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

  std::string pcd_0, pcd_1, pcd_2, pcd_3;

  if (argc == 5) {
    pcd_0 = argv[1];
    pcd_1 = argv[2];
    pcd_2 = argv[3];
    pcd_3 = argv[4];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
    pcd_1 = getAbsolutePath(default_input_file[1]);
    pcd_2 = getAbsolutePath(default_input_file[2]);
    pcd_3 = getAbsolutePath(default_input_file[3]);
  }

  // Input
  if (loadPCDFile<PointXYZ>(pcd_0, cloud_source) < 0) {
    std::cerr
        << "Failed to read alignment source point cloud, please check scia_source.pcd"
        << std::endl;
    return (-1);
  }
  if (loadPCDFile<PointXYZ>(pcd_1, cloud_target) < 0) {
    std::cerr
        << "Failed to read alignment target point cloud, please check scia_target.pcd"
        << std::endl;
    return (-1);
  }
  if (loadPCDFile<FPFHSignature33>(pcd_2, FPFH_cloud_source) < 0) {
    std::cerr << "Failed to read FPFH feature cloud of alignment source point cloud, "
                 "please check scia_source_fpfh33.pcd"
              << std::endl;
    return (-1);
  }
  if (loadPCDFile<FPFHSignature33>(pcd_3, FPFH_cloud_target) < 0) {
    std::cerr << "Failed to read FPFH feature cloud of alignment target point cloud, "
                 "please check scia_target_fpfh33.pcd"
              << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
