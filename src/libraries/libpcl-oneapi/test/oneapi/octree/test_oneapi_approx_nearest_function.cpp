/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2020-, Open Perception
 *
 *  All rights reserved
 */

#include <pcl/common/distances.h>
#include <pcl/io/pcd_io.h>
#include <pcl/octree/octree_search.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include "../include/pcl/test/common.h"

#include <algorithm>
#include <array> // for std::array
#include <fstream>
#include <iostream>

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_src(new pcl::PointCloud<pcl::PointXYZ>);
pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_query(new pcl::PointCloud<pcl::PointXYZ>);

std::vector<std::string> default_input_file{"test_P.pcd", "test_Q.pcd"};

TEST(PCL_OneAPI_Octree, OneAPI_Octree_approxNearestSearch)
{

  /*
  the test points create an octree with bounds (-1, -1, -1) and (1, 1, 1).
  point q, represents a query point
  ------------------------------------
  |                |                 |
  |                |                 |
  |                |                 |
  |                |                 |
  |                |                 |
  |----------------------------------|
  | x     | q      |                 |
  |       |        |                 |
  |-------|--------|                 |
  |       | y      |                 |
  |       |        |                 |
  ------------------------------------
  the final two point are positioned such that point 'x' is farther from query point 'q'
  than 'y', but the voxel containing 'x' is closer to  'q' than the voxel containing 'y'
  */

  const std::array<pcl::PointXYZ, 10> coords{
      pcl::PointXYZ{-1.f, -1.f, -1.f},
      pcl::PointXYZ{-1.f, -1.f, 1.f},
      pcl::PointXYZ{-1.f, 1.f, -1.f},
      pcl::PointXYZ{-1.f, 1.f, 1.f},
      pcl::PointXYZ{1.f, -1.f, -1.f},
      pcl::PointXYZ{1.f, -1.f, 1.f},
      pcl::PointXYZ{1.f, 1.f, -1.f},
      pcl::PointXYZ{1.f, 1.f, 1.f},
      pcl::PointXYZ{-0.9f, -0.2f, -0.75f},
      pcl::PointXYZ{-0.4f, -0.6f, -0.75f},
  };

  // While the GPU implementation has a fixed depth of 10 levels, octree depth in the
  // CPU implementation can vary based on the leaf size set by the user, which can
  // affect the results. Therefore results would only tally if depths match.
  // generate custom pointcloud
  constexpr pcl::index_t point_size = 1000 * coords.size();
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>(point_size, 1);

  // copy chunks of 10 points at the same time
  for (auto it = cloud->begin(); it != cloud->cend(); it += coords.size())
    std::copy(coords.cbegin(), coords.cend(), it);

  const std::vector<pcl::PointXYZ> queries = {
      {-0.4, -0.2, -0.75}, // should be different across CPU and GPU if different
                           // traversal methods are used
      {-0.6, -0.2, -0.75}, // should be same across CPU and GPU
      {1.1, 1.1, 1.1},     // out of range query
  };

  // prepare device cloud
  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(cloud->points);

  // gpu build
  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  // build host octree
  constexpr float host_octree_resolution = 0.05;
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree_host(
      host_octree_resolution);
  octree_host.setInputCloud(cloud);
  octree_host.addPointsFromInputCloud();

  // upload queries
  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(queries);

  // prepare output buffers on device
  pcl::oneapi::NeighborIndices result_device(queries.size(), 1);
  pcl::Indices result_host_pcl(queries.size());
  std::vector<int> result_host_gpu(queries.size());
  std::vector<float> dists_pcl(queries.size());
  std::vector<float> dists_gpu(queries.size());
  pcl::oneapi::Octree::ResultSqrDists dists_device;

  // search GPU shared
  octree_device.approxNearestSearch(queries_device, result_device, dists_device);

  for (size_t i = 0; i < queries.size(); ++i) {
    octree_host.approxNearestSearch(queries[i], result_host_pcl[i], dists_pcl[i]);
    octree_device.approxNearestSearchHost(queries[i], result_host_gpu[i], dists_gpu[i]);
  }

  ASSERT_EQ(result_device.data.size(), result_host_gpu.size());

  for (size_t i = 0; i < result_device.data.size(); i++)
    ASSERT_EQ(result_device.data[i], result_host_gpu[i]);

  const std::array<float, 3> expected_sqr_dists{
      pcl::squaredEuclideanDistance(coords[8], queries[0]),
      pcl::squaredEuclideanDistance(coords[8], queries[1]),
      pcl::squaredEuclideanDistance(coords[7], queries[2])};

  for (size_t i = 0; i < queries.size(); ++i) {
    ASSERT_NEAR(dists_pcl[i], dists_gpu[i], 0.001);
    ASSERT_NEAR(dists_gpu[i], dists_device[i], 0.001);
    ASSERT_NEAR(dists_device[i], expected_sqr_dists[i], 0.001);
  }
}

// test with pcd files as input and query
TEST(PCL_OneAPI_Octree, OneAPI_Octree_approxNearestSearch_pcd)
{
  unsigned int query_size = cloud_query->points.size();
  pcl::Indices result_host_pcl(query_size);
  std::vector<float> dists_pcl(query_size);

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
  pcl::oneapi::NeighborIndices result_device(query_size, 1);
  pcl::oneapi::Octree::ResultSqrDists dists_device;

  // oneAPI search
  octree_device.approxNearestSearch(queries_device, result_device, dists_device);

  // search on host
  for (unsigned int idx = 0; idx < query_size; idx++) {
    // define a search point
    pcl::PointXYZ searchPoint((*cloud_query)[idx]);

    // execute octree approx nearest search
    octree_device.approxNearestSearchHost(
        searchPoint, result_host_pcl[idx], dists_pcl[idx]);
  }

  // compare results
  // For some dataset, the host have slightly different output compare to oneapi
  // version.
  int failure = 0;
  for (size_t i = 0; i < query_size; ++i) {
    if (result_device.data[i] != result_host_pcl[i]) {
      failure++;
      // std::cout << "Mismatch at index=" << i << " expected=" << result_host_pcl[i] <<
      // " actual=" << result_device.data[i] << "\n";
    }

    if (abs(dists_device[i] - dists_pcl[i]) > 1e-2) {
      failure++;
      // std::cout << "Mismatch at index=" << i << " expected=" << dists_pcl[i] << "
      // actual=" << dists_device[i] << "\n";
    }

    if (failure > query_size * 0.0001) {
      EXPECT_TRUE(failure < query_size * 0.0001);
      break;
    }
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

  std::string pcd_0, pcd_1;

  if (argc == 2) {
    std::string in(argv[1]);
    if (in.find("gtest_filter") != std::string::npos) {
      pcd_0 = getAbsolutePath(default_input_file[0]);
      pcd_1 = getAbsolutePath(default_input_file[1]);
    }
  }
  else if (argc == 3) {
    pcd_0 = argv[1];
    pcd_1 = argv[2];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
    pcd_1 = getAbsolutePath(default_input_file[1]);
  }

  // Load src cloud
  if (pcl::io::loadPCDFile(pcd_0, *cloud_src) < 0) {
    std::cerr << "Failed to read " << pcd_0 << std::endl;
    return -1;
  }

  // Load query cloud
  if (pcl::io::loadPCDFile(pcd_1, *cloud_query) < 0) {
    std::cerr << "Failed to read " << pcd_1 << std::endl;
    return -1;
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
