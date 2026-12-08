/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2011, Willow Garage, Inc.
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
 *  Author: Anatoly Baskeheev, Itseez Ltd, (myname.mysurname@mycompany.com)
 */

#if defined _MSC_VER
#pragma warning(disable : 4996 4530)
#endif

#include <gtest/gtest.h>

#include "../include/pcl/test/common.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

#if defined _MSC_VER
#pragma warning(disable : 4521)
#endif

#if defined _MSC_VER
#pragma warning(default : 4521)
#endif

#include <pcl/common/time.h>
#include <pcl/io/pcd_io.h>
#include <pcl/io/ply_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/surface/mls.h>
#include <pcl/search/kdtree.h>
#include <pcl/surface/mls.h>
#include <pcl/point_cloud.h>

#include "yaml-cpp/yaml.h"

using namespace pcl::oneapi;

YAML::Node config_node;
pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_ptr(new pcl::PointCloud<pcl::PointXYZ>());

pcl::PointCloud<pcl::PointNormal> mls_points;
pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls;
pcl::search::KdTree<pcl::PointXYZ>::Ptr tree(new pcl::search::KdTree<pcl::PointXYZ>);

pcl::PointCloud<pcl::PointNormal> mls_points_oneapi;
pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls_oneapi;
pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr
    tree_oneapi(new pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>);

constexpr int NUM_ITERS = 3;
constexpr int SPEED_UP = 4;

int
loadCloud(const std::string& file, pcl::PointCloud<pcl::PointXYZ>& cloud)
{
  int result = pcl::io::loadPCDFile(file, cloud);
  if (result != -1)
    return result;

  std::string name = file.substr(0, file.find_last_of("."));

  result = pcl::io::loadPCDFile(name + ".pcd", cloud);
  if (result != -1)
    return result;

  result = pcl::io::loadPLYFile(name + ".ply", cloud);
  if (result != -1)
    return result;

  return result;
}

void
time_run(pcl::PointCloud<pcl::PointNormal>& output,
         std::string test_desc,
         bool cpu,
         double& time_taken)
{
  auto start = getTimeStamp();
  for (int iter = 0; iter < NUM_ITERS; iter++) {
    (cpu == 1) ? mls.process(output) : mls_oneapi.process(output);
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

TEST(PCL_ONEAPI_MLS, test_projection_normal_simple)
{
  std::vector<float> radius = config_node["radius_p"].as<std::vector<float>>();

  // Setup for original version
  mls.setProjectionMethod(pcl::MLSResult::SIMPLE);
  mls.setPolynomialOrder(2);

  // Setup for oneapi version
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::SIMPLE);
  mls_oneapi.setPolynomialOrder(2);

  // WARM UP
  mls_oneapi.setSearchRadius(radius.at(0));
  mls_oneapi.process(mls_points_oneapi);

  for (int i = 0; i < radius.size(); i++) {
    double serial_time, oneapi_time;

    mls_oneapi.setSearchRadius(radius.at(i));
    time_run(mls_points_oneapi, "Test Projection Normal Simple", 0, oneapi_time);

    mls.setSearchRadius(radius.at(i));
    time_run(mls_points, "Test Projection Normal Simple", 1, serial_time);

    EXPECT_GE(serial_time / oneapi_time, SPEED_UP);
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_normal_orthogonal)
{
  std::vector<float> radius = config_node["radius_p"].as<std::vector<float>>();

  // Setup for original version
  mls.setProjectionMethod(pcl::MLSResult::ORTHOGONAL);
  mls.setPolynomialOrder(2);

  // Setup for oneapi version
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::ORTHOGONAL);
  mls_oneapi.setPolynomialOrder(2);

  // WARM UP
  mls_oneapi.setSearchRadius(radius.at(0));
  mls_oneapi.process(mls_points_oneapi);

  for (int i = 0; i < radius.size(); i++) {
    double serial_time, oneapi_time;

    mls_oneapi.setSearchRadius(radius.at(i));
    time_run(mls_points_oneapi, "Test Projection Normal Orthogonal", 0, oneapi_time);

    mls.setSearchRadius(radius.at(i));
    time_run(mls_points, "Test Projection Normal Orthogonal", 1, serial_time);

    EXPECT_GE(serial_time / oneapi_time, SPEED_UP);
  }
}

/* ---[ */
int
main(int argc, char** argv)
{
  std::string configFile;
  if (argv[1] != NULL)
    config_node = YAML::LoadFile(argv[1]);
  else {
    std::vector<std::string> possible_config_path = {
        "../surface/mls_config.yaml",
        "../test/oneapi/surface/mls_config.yaml",
        "/opt/intel/pcl/oneapi/configs/mls_config.yaml"};
    for (auto& file : possible_config_path) {
      std::ifstream f(file);
      if (f.is_open()) {
        config_node = YAML::LoadFile(file);
        break;
      }
    }
  }

  std::string test_file = config_node["test_file_p"].as<std::string>();
  int block_size = config_node["block_size"].as<int>();

  std::string absolute_test_file_path = getAbsolutePath(test_file);

  if (loadCloud(absolute_test_file_path.c_str(), *cloud_ptr) == -1) {
    return -1;
  }

  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";

  // Setup for original version
  mls.setComputeNormals(true);
  mls.setInputCloud(cloud_ptr);
  mls.setSearchMethod(tree);

  // Setup for oneapi version
  mls_oneapi.setComputeNormals(true);
  mls_oneapi.setInputCloud(cloud_ptr);
  mls_oneapi.setSearchMethod(tree_oneapi);
  mls_oneapi.setSearchBlockSize(block_size);

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
