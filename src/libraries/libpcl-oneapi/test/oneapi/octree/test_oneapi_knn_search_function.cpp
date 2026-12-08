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

#include <pcl/common/time.h>
#include <pcl/octree/octree_search.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include "oneapi_data_source.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>

using namespace pcl::oneapi;

struct PriorityPair {
  int index;
  float dist2;

  bool
  operator<(const PriorityPair& other) const
  {
    return dist2 < other.dist2;
  }

  bool
  operator==(const PriorityPair& other) const
  {
    return dist2 == other.dist2 && index == other.index;
  }
};

void
test_oneapi_knn_search(unsigned int k)
{
  DataGenerator data;
  data.data_size = 871000;
  data.tests_num = 10000;
  data.cube_size = 1024.f;
  data.max_radius = data.cube_size / 30.f;
  data.shared_radius = data.cube_size / 30.f;
  // data.printParams();

  const float host_octree_resolution = 25.f;

  // generate
  data();

  // prepare device cloud
  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(data.points);

  // prepare host cloud
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_host(new pcl::PointCloud<pcl::PointXYZ>);
  cloud_host->width = data.points.size();
  cloud_host->height = 1;
  cloud_host->points.resize(cloud_host->width * cloud_host->height);
  std::transform(data.points.cbegin(),
                 data.points.cend(),
                 cloud_host->begin(),
                 DataGenerator::ConvPoint<pcl::PointXYZ>());

  // gpu build
  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  // build host octree
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree_host(
      host_octree_resolution);
  octree_host.setInputCloud(cloud_host);
  octree_host.addPointsFromInputCloud();

  // upload queries
  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(data.queries);

  // prepare output buffers on host
  std::vector<pcl::Indices> result_host(data.tests_num);
  std::vector<std::vector<float>> dists_host(data.tests_num);
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    result_host[i].reserve(k);
    dists_host[i].reserve(k);
  }

  // prepare output buffers on device
  pcl::oneapi::NeighborIndices result_device;
  pcl::oneapi::Octree::ResultSqrDists result_sqr_distances;

  // search GPU shared
  octree_device.nearestKSearchBatch(
      queries_device, k, result_device, result_sqr_distances);

  // search CPU
  for (std::size_t i = 0; i < data.tests_num; ++i)
    octree_host.nearestKSearch(data.queries[i], k, result_host[i], dists_host[i]);

  // verify results
  for (std::size_t i = 0; i < data.tests_num; ++i) {
    const auto& results_host_cur = result_host[i];
    std::vector<float>& dists_host_cur = dists_host[i];

    int beg = i * k;
    int end = beg + k;

    const auto beg_dist2 = result_sqr_distances + beg;
    const auto end_dist2 = result_sqr_distances + end;

    const std::vector<int> result_gpu_cur(result_device.data + beg,
                                          result_device.data + end);
    const std::vector<float> dists_gpu_cur(beg_dist2, end_dist2);

    std::vector<PriorityPair> pairs_host;
    std::vector<PriorityPair> pairs_gpu;
    for (int n = 0; n < k; ++n) {
      PriorityPair host;
      host.index = results_host_cur[n];
      host.dist2 = dists_host_cur[n];
      pairs_host.push_back(host);

      PriorityPair gpu;
      gpu.index = result_gpu_cur[n];
      gpu.dist2 = dists_gpu_cur[n];
      pairs_gpu.push_back(gpu);
    }

    std::sort(pairs_host.begin(), pairs_host.end());
    std::sort(pairs_gpu.begin(), pairs_gpu.end());

    while (pairs_host.size()) {
      // No check if indexes are equal as for some result points dists are
      // the same or very near so cpu indexes and oneapi indexes may be in
      // different order.
      EXPECT_NEAR(pairs_host.back().dist2, pairs_gpu.back().dist2, 1e-2);

      pairs_host.pop_back();
      pairs_gpu.pop_back();
    }
  }
}

TEST(PCL_OctreeOneAPI, OneAPI_Octree_KNNSearch)
{
  const unsigned int test_max_k = 20;

  for (unsigned int i = 1; i <= test_max_k; i++) {
    test_oneapi_knn_search(i);
  }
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
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
