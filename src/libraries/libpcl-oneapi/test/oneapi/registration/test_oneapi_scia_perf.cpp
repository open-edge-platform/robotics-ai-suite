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

#include <chrono>

using namespace pcl;
using namespace pcl::io;

constexpr int NUM_ITERS = 3;
constexpr float SPEED_UP = 8;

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

void
time_run(PointCloud<PointXYZ>& output,
         std::string test_desc,
         bool cpu,
         double& time_taken)
{
  auto start = getTimeStamp();
  for (int iter = 0; iter < NUM_ITERS; iter++) {
    (cpu == true) ? scia_serial.align(output) : scia.align(output);
  }
  auto end = getTimeStamp();

  time_taken = (end - start) / (double)NUM_ITERS * 1000.0;

  if (cpu)
    std::cout << "CPU time for " << test_desc << " " << time_taken << " milliseconds"
              << "\n";
  else
    std::cout << "OneAPI time for " << test_desc << " " << time_taken << " milliseconds"
              << "\n";
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(PCL, SampleConsensusInitialAlignmentDPCPPPerf)
{
  double serial_time, oneapi_time;

  // DPCPP
  srand(1);
  scia.setInputSource(cloud_source.makeShared());
  scia.setInputTarget(cloud_target.makeShared());
  scia.setSourceFeatures(FPFH_cloud_source.makeShared());
  scia.setTargetFeatures(FPFH_cloud_target.makeShared());
  scia.setMinSampleDistance(SACdismin);
  scia.setNumberOfSamples(SCANum);
  scia.setCorrespondenceRandomness(SCAradomn);
  scia.align(cloud_result); // warmup
  std::cerr << "Starting the align iterations" << std::endl;
  time_run(cloud_result, "SampleConsensusInitialAlignment", false, oneapi_time);

  // PCL CPU
  srand(1);
  scia_serial.setInputSource(cloud_source.makeShared());
  scia_serial.setInputTarget(cloud_target.makeShared());
  scia_serial.setSourceFeatures(FPFH_cloud_source.makeShared());
  scia_serial.setTargetFeatures(FPFH_cloud_target.makeShared());
  scia_serial.setMinSampleDistance(SACdismin);
  scia_serial.setNumberOfSamples(SCANum);
  scia_serial.setCorrespondenceRandomness(SCAradomn);
  scia_serial.align(cloud_result_serial); // warmup
  std::cerr << "Starting the align iterations" << std::endl;
  time_run(cloud_result_serial, "SampleConsensusInitialAlignment", true, serial_time);

  // Expectation
  EXPECT_GE(serial_time / oneapi_time, SPEED_UP);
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
