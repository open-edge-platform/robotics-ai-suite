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
#include <pcl/octree/octree_impl.h>
#include <pcl/octree/octree_pointcloud_adjacency.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"
#include "oneapi_data_source.hpp"
#include "yaml-cpp/yaml.h"

#include <iomanip>
#include <numeric>
#include <vector>

using namespace std;
using namespace pcl;
using namespace octree;
using namespace pcl::oneapi;

YAML::Node config_node;

double
roundToThousandths(double number)
{
  return floor(number * 1000.0 + .5) / 1000.0;
}

void
cpu_radius_search(int data_size, unsigned int query_size, double searchRadius)
{
  DataGenerator data;
  data.data_size = data_size;
  data.tests_num = query_size;
  data.shared_radius = searchRadius;
  data.cube_size = 10.f;
  data.max_radius = data.cube_size;
  // generate
  data();
  std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point t2 = std::chrono::steady_clock::now();
  std::chrono::duration<double, std::ratio<1, 1000>> time_span =
      std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
          t2 - t1);
  double avg_time = 0;
  float avg_result_size = 0;
  std::vector<float> cloudNWRRadius;
  // instantiate point clouds
  PointCloud<PointXYZ>::Ptr cloudIn(new PointCloud<PointXYZ>());

  // srand (static_cast<unsigned int> (time (nullptr)));
  cloudIn->width = data_size;
  cloudIn->height = 1;
  cloudIn->points.resize(cloudIn->width * cloudIn->height);

  // generate point cloud data
  for (std::size_t i = 0; i < data_size; i++) {
    // (*cloudIn)[i] = PointXYZ (static_cast<float> (10.0 * rand () / RAND_MAX),
    // static_cast<float> (10.0 * rand () / RAND_MAX),
    // static_cast<float> (10.0  * rand () / RAND_MAX));
    (*cloudIn)[i] = data.points[i];
  }
  OctreePointCloudSearch<PointXYZ> octree(0.001);
  // build octree
  octree.setInputCloud(cloudIn);
  // if (maxObjsPerLeaf != 0)
  // octree.enableDynamicDepth (maxObjsPerLeaf);
  octree.addPointsFromInputCloud();

  for (unsigned int idx = 0; idx < query_size; idx++) {
    // // define a random search point
    // PointXYZ searchPoint (static_cast<float> (10.0 * rand () / RAND_MAX),
    // static_cast<float> (10.0 * rand () / RAND_MAX),
    // static_cast<float> (10.0 * rand () / RAND_MAX));
    Indices cloudNWRSearch;

    // execute octree radius search
    t1 = std::chrono::steady_clock::now();
    octree.radiusSearch(
        data.queries[idx], searchRadius, cloudNWRSearch, cloudNWRRadius);
    t2 = std::chrono::steady_clock::now();
    time_span =
        std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
            t2 - t1);
    avg_time += time_span.count();
    avg_result_size += cloudNWRRadius.size();
  }
  avg_result_size /= query_size;
  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << roundToThousandths(avg_time) << " ms. Radius:" << std::setfill(' ')
            << std::setw(5) << searchRadius << " Query: " << std::setw(6) << query_size
            << " Data_Size: " << std::setw(7) << data_size
            << "  Result: " << std::setw(5) << int(avg_result_size) << std::endl;
}

TEST(PCL_OneAPI_Octree, CPU_Octree_Radius_Search_Random_Input)
{
  const YAML::Node& all_tests_node = config_node["All_Tests"];
  int test_num = config_node["test_num"].as<int>();
  double searchRadius = 2;
  unsigned int test_runs = 100;
  int data_size = 0;

  for (YAML::const_iterator it = all_tests_node.begin(); it != all_tests_node.end();
       ++it) {
    const YAML::Node& test_node = *it;
    std::vector<int> point_size = test_node["point_size"].as<std::vector<int>>();
    std::vector<int> query = test_node["query"].as<std::vector<int>>();
    std::vector<float> radius = test_node["radius"].as<std::vector<float>>();

    for (int i = 0; i < test_num; i++) {
      if (point_size.size() == 1) {
        data_size = point_size[0];
      }
      else {
        data_size = point_size[i];
      }

      if (query.size() == 1) {
        test_runs = query[0];
      }
      else {
        test_runs = query[i];
      }

      if (radius.size() == 1) {
        searchRadius = radius[0];
      }
      else {
        searchRadius = radius[i];
      }
      cpu_radius_search(data_size, test_runs, searchRadius);
    }
    std::cout << "-----------------------" << std::endl;
  }
}

void
oneapi_radius_search(int data_size,
                     unsigned int query,
                     double radius,
                     bool print_result = true)
{
  DataGenerator data;
  data.data_size = data_size; // 871000;
  data.tests_num = query;     // 10000;
  data.shared_radius = radius;
  data.cube_size = 10.f;
  data.max_radius = data.cube_size;
  // generate
  data();

  // data.printParams();
  std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point t2 = std::chrono::steady_clock::now();
  std::chrono::duration<double, std::ratio<1, 1000>> time_span =
      std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
          t2 - t1);
  const int max_answers = 30000;

  // prepare gpu cloud

  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(data.points);

  // gpu build
  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  // upload queries
  pcl::oneapi::Octree::Queries queries_device;
  pcl::oneapi::Octree::Radiuses radiuses_device;
  queries_device.upload(data.queries);
  radiuses_device.upload(data.radiuses);

  // prepare output buffers on device

  pcl::oneapi::NeighborIndices result_device1(queries_device.size(), max_answers);
  pcl::oneapi::NeighborIndices result_device2(queries_device.size(), max_answers);
  pcl::oneapi::NeighborIndices result_device3(data.indices.size(), max_answers);

  // search GPU shared
  t1 = std::chrono::steady_clock::now();
  octree_device.radiusSearch(
      queries_device, data.shared_radius, max_answers, result_device1);
  t2 = std::chrono::steady_clock::now();
  time_span =
      std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
          t2 - t1);
  // download results
  std::vector<int> sizes1;
  result_device1.sizes.download(sizes1);
  float avg_size1 =
      std::accumulate(sizes1.begin(), sizes1.end(), 0) * (1.f / sizes1.size());

  std::vector<int> downloaded_buffer1, results_batch;
  result_device1.data.download(downloaded_buffer1);

  // std::cout << "PCL(GPU) average: " <<   << " ms. Radius:"<<
  // <<" Query: "<<<<" data size: "<<<<" Result: "<<result_device1.data.size()<<
  // " "<<<<std::endl;
  if (print_result) {
    std::cout << "PCL(GPU) average: " << std::setfill(' ') << std::setw(10)
              << roundToThousandths(time_span.count())
              << " ms. Radius:" << std::setfill(' ') << std::setw(5)
              << data.shared_radius << " Query: " << std::setw(6) << data.tests_num
              << " Data_Size: " << std::setw(7) << data.data_size
              << "  Result: " << std::setw(5) << int(avg_size1) << std::endl;
  }
}

TEST(PCL_OneAPI_Octree, OneAPI_Octree_Radius_Search_Random_Input)
{
  float searchRadius = 2;
  float query_size = 100;
  float data_size = 100;

  const YAML::Node& all_tests_node = config_node["All_Tests"];
  int test_num = config_node["test_num"].as<int>();
  // OneAPI needs runtime compilation for the very first time.
  // Dummy run first so the time won't be counted as execution time.
  oneapi_radius_search(data_size, query_size, searchRadius, false);
  for (YAML::const_iterator it = all_tests_node.begin(); it != all_tests_node.end();
       ++it) {
    const YAML::Node& test_node = *it;
    std::vector<int> point_size = test_node["point_size"].as<std::vector<int>>();
    std::vector<int> query = test_node["query"].as<std::vector<int>>();
    std::vector<float> radius = test_node["radius"].as<std::vector<float>>();

    for (int i = 0; i < test_num; i++) {
      if (point_size.size() == 1) {
        data_size = point_size[0];
      }
      else {
        data_size = point_size[i];
      }

      if (query.size() == 1) {
        query_size = query[0];
      }
      else {
        query_size = query[i];
      }

      if (radius.size() == 1) {
        searchRadius = radius[0];
      }
      else {
        searchRadius = radius[i];
      }
      oneapi_radius_search(data_size, query_size, searchRadius);
    }
    std::cout << "-----------------------" << std::endl;
  }
}

TEST(PCL_OneAPI_Octree, OneAPI_Octree_Radius_Search_Performance)
{
  double searchRadius = 10.06;
  string pcd_file = config_node["pcd_file"].as<string>();
  string query_file = config_node["query_file"].as<string>();
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_src(new pcl::PointCloud<pcl::PointXYZ>);
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_query(new pcl::PointCloud<pcl::PointXYZ>);

  pcd_file = getAbsolutePath(pcd_file);
  query_file = getAbsolutePath(query_file);

  if (pcl::io::loadPCDFile<pcl::PointXYZ>(pcd_file, *cloud_src) == -1) {
    FAIL();
  }
  if (pcl::io::loadPCDFile<pcl::PointXYZ>(query_file, *cloud_query) == -1) {
    FAIL();
  }

  std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
  std::chrono::steady_clock::time_point t2 = std::chrono::steady_clock::now();
  std::chrono::duration<double, std::ratio<1, 1000>> time_span =
      std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
          t2 - t1);
  unsigned int query_size = cloud_query->points.size();
  double cpu_avg_time = 0;
  float avg_result_size = 0;
  std::vector<float> cloudNWRRadius;

  OctreePointCloudSearch<PointXYZ> octree(0.001);
  // build octree
  octree.setInputCloud(cloud_src);
  // if (maxObjsPerLeaf != 0)
  // octree.enableDynamicDepth (maxObjsPerLeaf);
  octree.addPointsFromInputCloud();

  for (unsigned int idx = 0; idx < query_size; idx++) {
    // define a random search point
    PointXYZ searchPoint((*cloud_query)[idx]);
    Indices cloudNWRSearch;

    // execute octree radius search
    t1 = std::chrono::steady_clock::now();
    octree.radiusSearch(searchPoint, searchRadius, cloudNWRSearch, cloudNWRRadius);
    t2 = std::chrono::steady_clock::now();
    time_span =
        std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
            t2 - t1);
    cpu_avg_time += time_span.count();
    avg_result_size += cloudNWRRadius.size();
  }
  avg_result_size /= query_size;
  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << roundToThousandths(cpu_avg_time) << " ms. Radius:" << std::setfill(' ')
            << std::setw(5) << searchRadius << " Query: " << std::setw(6) << query_size
            << " Data_Size: " << std::setw(7) << cloud_src->points.size()
            << "  Result: " << std::setw(5) << int(avg_result_size) << std::endl;

  const int max_answers = 10000;
  double oneapi_avg_time = 0;
  // prepare gpu cloud
  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(cloud_src->points);

  // gpu build
  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  // upload queries
  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(cloud_query->points);

  // prepare output buffers on device
  pcl::oneapi::NeighborIndices result_device1(queries_device.size(), max_answers);
  octree_device.radiusSearch(queries_device, searchRadius, max_answers, result_device1);
  // search GPU shared
  int iteration = 5;
  for (unsigned int idx = 0; idx < iteration; idx++) {
    t1 = std::chrono::steady_clock::now();
    octree_device.radiusSearch(
        queries_device, searchRadius, max_answers, result_device1);
    t2 = std::chrono::steady_clock::now();
    time_span =
        std::chrono::duration_cast<std::chrono::duration<double, std::ratio<1, 1000>>>(
            t2 - t1);
    oneapi_avg_time += time_span.count();
  }
  oneapi_avg_time /= iteration;
  // download results
  std::vector<int> sizes1;
  result_device1.sizes.download(sizes1);
  float avg_size1 =
      std::accumulate(sizes1.begin(), sizes1.end(), 0) * (1.f / sizes1.size());

  std::vector<int> downloaded_buffer1, results_batch;
  result_device1.data.download(downloaded_buffer1);

  std::cout << "PCL(OneAPI) average: " << std::setfill(' ') << std::setw(10)
            << roundToThousandths(oneapi_avg_time)
            << " ms. Radius:" << std::setfill(' ') << std::setw(5) << searchRadius
            << " Query: " << std::setw(6) << cloud_query->points.size()
            << " Data_size: " << std::setw(7) << cloud_src->points.size()
            << "  Result: " << std::setw(5) << int(avg_size1) << std::endl;
  EXPECT_GE(cpu_avg_time / oneapi_avg_time, 25);
}

int
main(int argc, char** argv)
{
  std::vector<std::string> possible_config_path = {
      "../octree/octree_config.yaml",
      "../test/oneapi/octree/octree_config.yaml",
      "/opt/intel/pcl/oneapi/configs/octree_config.yaml"};
  for (auto& file : possible_config_path) {
    std::ifstream f(file);
    if (f.is_open()) {
      config_node = YAML::LoadFile(file);
      break;
    }
  }

  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
