/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2011, Willow Garage, Inc.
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
 *
 */
#include <pcl/common/distances.h>
#include <pcl/common/time.h>
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/search/kdtree.h>
#include <pcl/search/kdtree.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

#include <iostream>

using namespace pcl;
using namespace pcl::io;

pcl::PointCloud<PointXYZ>::Ptr cloud(new pcl::PointCloud<PointXYZ>);
pcl::PointCloud<PointXYZ>::Ptr cloud_big(new pcl::PointCloud<PointXYZ>);

std::vector<std::string> default_input_file{"test_0.pcd", "test_1.pcd"};

constexpr int NUM_ITERS = 5;

template <typename Functor>
void
time_run(Functor func, std::string test_desc, bool cpu, double& time_taken)
{
  auto start = getTimeStamp();
  for (int iter = 0; iter < NUM_ITERS; iter++) {
    func();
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

TEST(PCL, KdTree_multipointKnnSearchPerf)
{
  unsigned int no_of_neighbors = 6;

  pcl::oneapi::search::KdTree<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud_big);

  pcl::search::KdTree<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud_big);

  std::vector<std::vector<float>> dists;
  std::vector<pcl::Indices> indices;
  // Warmup
  kdtree_oneapi.nearestKSearch(cloud_big, no_of_neighbors, indices, dists);

  double serial_time, oneapi_time;
  auto oneapi_lambda = [&]() {
    kdtree_oneapi.nearestKSearch(cloud_big, no_of_neighbors, indices, dists);
  };

  time_run(oneapi_lambda, "kdtree k-nearest neighbor search", false, oneapi_time);

  pcl::Indices k_indices;
  k_indices.resize(no_of_neighbors);
  std::vector<float> k_distances;
  k_distances.resize(no_of_neighbors);

  auto lambda = [&]() {
    for (std::size_t i = 0; i < cloud_big->size(); ++i) {
      kdtree.nearestKSearch((*cloud_big)[i], no_of_neighbors, k_indices, k_distances);
    }
  };
  time_run(lambda, "kdtree k-nearest neighbor search", true, serial_time);

  EXPECT_GE(serial_time / oneapi_time, 1.8);
}

TEST(PCL, KdTree_radiusSearchPerf)
{
  double radius = 0.25;

  pcl::oneapi::search::KdTree<PointXYZ> kdtree_oneapi(true);
  kdtree_oneapi.setInputCloud(cloud_big);

  pcl::search::KdTree<PointXYZ> kdtree(true);
  kdtree.setInputCloud(cloud_big);

  std::vector<std::vector<float>> dists;
  std::vector<pcl::Indices> indices;

  // Warmup
  kdtree_oneapi.radiusSearch(cloud_big, radius, indices, dists);

  double serial_time, oneapi_time;
  auto oneapi_lambda = [&]() {
    kdtree_oneapi.radiusSearch(cloud_big, radius, indices, dists);
  };

  time_run(oneapi_lambda, "kdtree radius search", false, oneapi_time);

  pcl::Indices k_indices;
  std::vector<float> k_distances;

  auto lambda = [&]() {
    for (std::size_t i = 0; i < cloud_big->size(); ++i) {
      kdtree.radiusSearch((*cloud_big)[i], radius, k_indices, k_distances);
    }
  };
  time_run(lambda, "kdtree radius search", true, serial_time);

  EXPECT_GE(serial_time / oneapi_time, 1.5);
}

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
  if (loadPCDFile(pcd_0, *cloud) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_P.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }
  if (loadPCDFile(pcd_1, *cloud_big) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_Q.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);

  return (RUN_ALL_TESTS());
}
