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
#include <pcl/test/gtest.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

#include <chrono>

using namespace pcl;
using namespace pcl::io;

PointCloud<PointXYZ> cloud_source, cloud_target;
constexpr int NUM_ITERS = 5;
constexpr int SPEED_UP = 2;
pcl::oneapi::IterativeClosestPoint<PointXYZ, PointXYZ> reg;
pcl::IterativeClosestPoint<PointXYZ, PointXYZ> reg_serial;
PointCloud<PointXYZ> cloud_reg, cloud_reg_serial;

std::vector<std::string> default_input_file{"test_P.pcd", "test_Q.pcd"};

void
time_run(PointCloud<PointXYZ>& output,
         std::string test_desc,
         bool cpu,
         double& time_taken)
{
  auto start = getTimeStamp();
  for (int iter = 0; iter < NUM_ITERS; iter++) {
    (cpu == true) ? reg_serial.align(output) : reg.align(output);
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
TEST(PCL, IterativeClosestPointDPCPPPerf)
{
  PointCloud<PointXYZ>::ConstPtr source(cloud_source.makeShared());

  reg.setMaximumIterations(20);
  reg.setTransformationEpsilon(1e-12);
  reg.setMaxCorrespondenceDistance(2);

  reg.setInputSource(source);
  reg.setInputTarget(cloud_target.makeShared());

  // Warmup
  reg.align(cloud_reg);

  double serial_time, oneapi_time;
  std::cerr << "Starting the align iterations" << std::endl;
  // Register
  time_run(cloud_reg, "ICP align", false, oneapi_time);

  reg_serial.setMaximumIterations(20);
  reg_serial.setTransformationEpsilon(1e-12);
  reg_serial.setMaxCorrespondenceDistance(2);

  reg_serial.setInputSource(source);
  reg_serial.setInputTarget(cloud_target.makeShared());

  std::cerr << "Starting the align iterations" << std::endl;
  // Register
  time_run(cloud_reg_serial, "ICP align", true, serial_time);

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
