/*
 * Copyright (c) 2022 Intel Corporation. All Rights Reserved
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
#include <pcl/common/time.h>
#include <pcl/io/pcd_io.h>
#include <pcl/octree/octree.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>

#include "../include/pcl/test/common.h"

using namespace std;
using namespace pcl;
using namespace octree;
using namespace pcl::oneapi;

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_src(new pcl::PointCloud<pcl::PointXYZ>);
pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_query(new pcl::PointCloud<pcl::PointXYZ>);

std::vector<std::string> default_input_file{"test_P.pcd", "test_Q.pcd"};

double
roundToThousandths(double number)
{
  return floor(number * 1000.0 + .5) / 1000.0;
}

TEST(PCL_OneAPI_Octree, OneAPI_Octree_KNNSearch_Performance)
{
  unsigned int query_size = cloud_query->points.size();
  Indices result_host_pcl(query_size);
  std::vector<float> dists_pcl(query_size);
  int k = 6;

  std::vector<pcl::Indices> result_host(query_size);
  std::vector<std::vector<float>> dists_host(query_size);
  for (std::size_t i = 0; i < query_size; ++i) {
    result_host[i].reserve(k);
    dists_host[i].reserve(k);
  }

  std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point t2 = std::chrono::steady_clock::now();
  std::chrono::duration<double, std::ratio<1, 1000>> time_span =
      std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
          t2 - t1);
  double cpu_avg_time = 0.0;
  double oneapi_avg_time = 0.0;

  OctreePointCloudSearch<PointXYZ> octree(0.001);

  // build octree
  octree.setInputCloud(cloud_src);
  octree.addPointsFromInputCloud();

  // search on CPU
  for (unsigned int idx = 0; idx < query_size; idx++) {
    // define a search point
    PointXYZ searchPoint((*cloud_query)[idx]);

    // execute octree approx nearest search
    t1 = std::chrono::steady_clock::now();
    octree.nearestKSearch(searchPoint, k, result_host[idx], dists_host[idx]);
    t2 = std::chrono::steady_clock::now();
    time_span =
        std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
            t2 - t1);
    cpu_avg_time += time_span.count();
  }

  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << roundToThousandths(cpu_avg_time) << " ms Query: " << std::setw(6)
            << query_size << " Data_Size: " << std::setw(7) << cloud_src->points.size()
            << std::endl;

  // prepare oneapi cloud
  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(cloud_src->points);

  // oneapi build octree
  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  // upload queries
  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(cloud_query->points);

  // prepare output buffers on device
  pcl::oneapi::NeighborIndices result_device(query_size, k);
  pcl::oneapi::Octree::ResultSqrDists dists_device;

  // warm up
  octree_device.nearestKSearchBatch(queries_device, k, result_device, dists_device);

  // oneapi search
  int iteration = 10;
  for (unsigned int idx = 0; idx < iteration; idx++) {
    t1 = std::chrono::steady_clock::now();
    octree_device.nearestKSearchBatch(queries_device, k, result_device, dists_device);
    t2 = std::chrono::steady_clock::now();
    time_span =
        std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
            t2 - t1);
    oneapi_avg_time += time_span.count();
  }
  oneapi_avg_time /= iteration;

  std::cout << "PCL(OneAPI) average: " << std::setfill(' ') << std::setw(10)
            << roundToThousandths(oneapi_avg_time) << " ms Query: " << std::setw(6)
            << cloud_query->points.size() << " Data_size: " << std::setw(7)
            << cloud_src->points.size() << std::endl;

  EXPECT_GE(cpu_avg_time / oneapi_avg_time, 10);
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

  // Load src cloud
  if (pcl::io::loadPCDFile(pcd_0, *cloud_src) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_P.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }

  // Load query cloud
  if (pcl::io::loadPCDFile(pcd_1, *cloud_query) < 0) {
    std::cerr << "Failed to read test file. Please check for `test_Q.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
