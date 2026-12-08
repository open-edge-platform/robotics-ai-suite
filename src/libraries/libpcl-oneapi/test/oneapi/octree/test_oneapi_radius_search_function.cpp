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

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include "oneapi_data_source.hpp"
#include "yaml-cpp/yaml.h"

#include <fstream>
#include <iostream>
#include <numeric>

using namespace pcl::oneapi;
YAML::Node config_node;

void
test_oneapi_radius_search(unsigned int data_size, unsigned int query_size, float radius)
{
  DataGenerator data;
  data.data_size = data_size;
  data.tests_num = query_size;
  data.cube_size = 10;
  data.max_radius = data.cube_size / 2.f;
  data.shared_radius = radius;
  // data.printParams();

  const int max_answers = 333;

  // generate
  data();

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

  // prepare output buffers on host
  std::vector<std::vector<int>> host_search1(data.tests_num);
  std::vector<std::vector<int>> host_search2(data.tests_num);
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    host_search1[i].reserve(max_answers);
    host_search2[i].reserve(max_answers);
  }

  // search GPU shared
  octree_device.radiusSearch(
      queries_device, data.shared_radius, max_answers, result_device1);

  // search GPU individual
  octree_device.radiusSearch(
      queries_device, radiuses_device, max_answers, result_device2);

  // search GPU shared with indices
  pcl::oneapi::Octree::Indices indices;
  indices.upload(data.indices);
  octree_device.radiusSearch(
      queries_device, indices, data.shared_radius, max_answers, result_device3);

  // search CPU
  octree_device.internalDownload();
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    octree_device.radiusSearchHost(
        data.queries[i], data.shared_radius, host_search1[i], max_answers);
    octree_device.radiusSearchHost(
        data.queries[i], data.radiuses[i], host_search2[i], max_answers);
  }

  // download results
  std::vector<int> sizes1;
  std::vector<int> sizes2;
  std::vector<int> sizes3;
  result_device1.sizes.download(sizes1);
  result_device2.sizes.download(sizes2);
  result_device3.sizes.download(sizes3);

  std::vector<int> downloaded_buffer1, downloaded_buffer2, downloaded_buffer3,
      results_batch;
  result_device1.data.download(downloaded_buffer1);
  result_device2.data.download(downloaded_buffer2);
  result_device3.data.download(downloaded_buffer3);

  // verify results
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    std::vector<int>& results_host = host_search1[i];

    int beg = i * max_answers;
    int end = beg + sizes1[i];

    results_batch.assign(downloaded_buffer1.begin() + beg,
                         downloaded_buffer1.begin() + end);

    std::sort(results_batch.begin(), results_batch.end());
    std::sort(results_host.begin(), results_host.end());

    if ((int)results_batch.size() == max_answers &&
        results_batch.size() < results_host.size() && max_answers)
      results_host.resize(max_answers);

    ASSERT_EQ((results_batch == results_host), true);
  }

  float avg_size1 =
      std::accumulate(sizes1.begin(), sizes1.end(), 0) * (1.f / sizes1.size());

  // std::cout << "avg_result_size1 = " << avg_size1 << std::endl;
  ASSERT_GT(avg_size1, 1);

  // verify results
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    std::vector<int>& results_host = host_search2[i];

    int beg = i * max_answers;
    int end = beg + sizes2[i];

    results_batch.assign(downloaded_buffer2.begin() + beg,
                         downloaded_buffer2.begin() + end);

    std::sort(results_batch.begin(), results_batch.end());
    std::sort(results_host.begin(), results_host.end());

    if ((int)results_batch.size() == max_answers &&
        results_batch.size() < results_host.size() && max_answers)
      results_host.resize(max_answers);

    ASSERT_EQ((results_batch == results_host), true);
  }

  float avg_size2 =
      std::accumulate(sizes2.begin(), sizes2.end(), 0) * (1.f / sizes2.size());

  // std::cout << "avg_result_size2 = " << avg_size2 << std::endl;
  ASSERT_GT(avg_size2, 1);

  // verify results
  for (std::size_t i = 0; i < data.tests_num; i += 2) {
    std::vector<int>& results_host = host_search1[i];

    int beg = i / 2 * max_answers;
    int end = beg + sizes3[i / 2];

    results_batch.assign(downloaded_buffer3.begin() + beg,
                         downloaded_buffer3.begin() + end);

    std::sort(results_batch.begin(), results_batch.end());
    std::sort(results_host.begin(), results_host.end());

    if ((int)results_batch.size() == max_answers &&
        results_batch.size() < results_host.size() && max_answers)
      results_host.resize(max_answers);

    ASSERT_EQ((results_batch == results_host), true);
  }

  float avg_size3 =
      std::accumulate(sizes3.begin(), sizes3.end(), 0) * (1.f / sizes3.size());

  // std::cout << "avg_result_size3 = " << avg_size3 << std::endl;
  ASSERT_GT(avg_size3, 1);
}

TEST(PCL_OneAPI_Octree, OneAPI_Octree_Radius_Search_Function)
{
  float searchRadius = 2;
  float query_size = 100;
  float data_size = 0;

  const YAML::Node& all_tests_node = config_node["All_Tests"];
  int test_num = config_node["test_num"].as<int>();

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
      test_oneapi_radius_search(data_size, query_size, searchRadius);
    }
    // std::cout << "-----------------------" << std::endl;
  }
}

TEST(PCL_OneAPI_Octree, NeighborIndicesDefaultsToQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();

  pcl::oneapi::NeighborIndices constructed(3, 4);
  EXPECT_EQ(&constructed.data.getQueue(), &default_queue);
  EXPECT_EQ(&constructed.sizes.getQueue(), &default_queue);

  pcl::oneapi::NeighborIndices created;
  created.create(3, 4);
  EXPECT_EQ(&created.data.getQueue(), &default_queue);
  EXPECT_EQ(&created.sizes.getQueue(), &default_queue);
}

TEST(PCL_OneAPI_Octree, UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  std::vector<pcl::PointXYZ> points{
      {0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
  pcl::oneapi::Octree::PointCloud cloud(points.size(), &caller_queue);
  cloud.upload(points);

  pcl::oneapi::Octree octree;
  octree.setQueue(caller_queue);
  octree.setCloud(cloud);
  octree.build();

  pcl::oneapi::Octree::Queries queries(points.size(), &caller_queue);
  queries.upload(points);
  pcl::oneapi::NeighborIndices results;
  octree.radiusSearch(queries, 1.1f, 4, results);

  EXPECT_EQ(&octree.getQueue(), &caller_queue);
  EXPECT_EQ(&results.data.getQueue(), &caller_queue);
  EXPECT_EQ(&results.sizes.getQueue(), &caller_queue);
}

int
main(int argc, char** argv)
{
  std::string configFile;
  if (argv[1] != NULL) {
    std::ifstream f(argv[1]);
    if (f.is_open()) {
      config_node = YAML::LoadFile(argv[1]);
    }
    else {
      std::cerr << "yaml config file invalid\n";
      return -1;
    }
  }
  else {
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
  }

  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
