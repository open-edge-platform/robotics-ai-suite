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
#include <pcl/common/io.h> // for copyPointCloud
#include <pcl/common/time.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/search/kdtree.h>
#include <pcl/search/kdtree.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <iostream>

using namespace pcl;

pcl::PointCloud<PointXYZ>::Ptr cloud(new pcl::PointCloud<PointXYZ>);
pcl::PointCloud<PointXYZ>::Ptr cloud_big(new pcl::PointCloud<PointXYZ>);

void
init()
{
  float resolution = 0.1f;
  for (float z = -0.5f; z <= 0.5f; z += resolution)
    for (float y = -0.5f; y <= 0.5f; y += resolution)
      for (float x = -0.5f; x <= 0.5f; x += resolution) {
        cloud->emplace_back(x, y, z);
        cloud_big->emplace_back((-0.5f + (float)rand() / (float)RAND_MAX),
                                (-0.5f + (float)rand() / (float)RAND_MAX),
                                (-0.5f + (float)rand() / (float)RAND_MAX));
      }

  cloud->width = cloud->size();
  cloud->height = 1;

  cloud_big->width = cloud->size();
  cloud_big->height = 1;
}

/* Test the templated NN search (for different query point types) */
TEST(PCL, KdTree_differentPointT)
{
  unsigned int no_of_neighbors = 20;

  pcl::oneapi::search::KdTree<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud_big);

  PointCloud<PointXYZRGB> cloud_rgb;
  copyPointCloud(*cloud_big, cloud_rgb);

  std::vector<pcl::Indices> k_indices;
  std::vector<std::vector<float>> k_distances;

  std::vector<pcl::Indices> k_indices_t;
  std::vector<std::vector<float>> k_distances_t;

  kdtree.nearestKSearchT<pcl::PointXYZRGB>(
      cloud_rgb, no_of_neighbors, k_indices_t, k_distances_t);
  kdtree.nearestKSearch(cloud_big, no_of_neighbors, k_indices, k_distances);

  EXPECT_EQ(k_indices.size(), k_indices_t.size());
  EXPECT_EQ(k_distances.size(), k_distances_t.size());

  for (std::size_t i = 0; i < cloud_rgb.size(); ++i) {
    EXPECT_EQ(k_indices[i].size(), k_indices_t[i].size());
    EXPECT_EQ(k_distances[i].size(), k_distances_t[i].size());
    for (std::size_t j = 0; j < no_of_neighbors; j++) {
      EXPECT_EQ(k_indices[i][j], k_indices_t[i][j]);
      EXPECT_TRUE(abs(k_distances[i][j] - k_distances_t[i][j]) < 1e-8f);
    }
  }
}

TEST(PCL, KdTree_multipointKnnSearch)
{
  unsigned int no_of_neighbors = 20;

  pcl::oneapi::search::KdTree<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud_big);

  pcl::search::KdTree<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud_big);

  std::vector<std::vector<float>> dists;
  std::vector<pcl::Indices> indices;
  kdtree_oneapi.nearestKSearch(cloud_big, no_of_neighbors, indices, dists);

  pcl::Indices k_indices;
  k_indices.resize(no_of_neighbors);
  std::vector<float> k_distances;
  k_distances.resize(no_of_neighbors);

  for (std::size_t i = 0; i < cloud_big->size(); ++i) {
    kdtree.nearestKSearch((*cloud_big)[i], no_of_neighbors, k_indices, k_distances);
    EXPECT_EQ(k_indices.size(), indices[i].size());
    EXPECT_EQ(k_distances.size(), dists[i].size());
    for (std::size_t j = 0; j < no_of_neighbors; j++) {
      EXPECT_EQ(k_indices[j], indices[i][j]);
      EXPECT_TRUE(abs(k_distances[j] - dists[i][j]) < 1e-8f);
    }
  }
}

TEST(PCL, KdTree_radiusSearch)
{
  double radius = 0.25;

  pcl::oneapi::search::KdTree<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud_big);

  pcl::search::KdTree<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud_big);

  std::vector<std::vector<float>> dists;
  std::vector<pcl::Indices> indices;

  int ret = kdtree_oneapi.radiusSearch(cloud_big, radius, indices, dists, -1);
  ASSERT_TRUE(ret != -1);

  pcl::Indices k_indices;
  std::vector<float> k_distances;

  for (std::size_t i = 0; i < cloud_big->size(); ++i) {
    kdtree.radiusSearch((*cloud_big)[i], radius, k_indices, k_distances, -1);
    EXPECT_EQ(k_indices.size(), indices[i].size());
    EXPECT_EQ(k_distances.size(), dists[i].size());
    for (std::size_t j = 0; j < indices[i].size(); j++) {
      EXPECT_EQ(k_indices[j], indices[i][j]);
      EXPECT_TRUE(abs(k_distances[j] - dists[i][j]) < 1e-8f);
    }
  }
}

int
main(int argc, char** argv)
{
  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";
  testing::InitGoogleTest(&argc, argv);
  init();

  // Testing using explicit instantiation of inherited class
  pcl::oneapi::search::KdTree<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud);

  return (RUN_ALL_TESTS());
}
