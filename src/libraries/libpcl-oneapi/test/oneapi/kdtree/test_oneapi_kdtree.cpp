/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2009-2011, Willow Garage, Inc.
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
#include <pcl/common/transforms.h>
#include <pcl/kdtree/kdtree_flann.h>
#include <pcl/oneapi/common/transforms.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <iostream> // For debug

using namespace pcl;

PointCloud<PointXYZ>::Ptr cloud(new PointCloud<PointXYZ>());
PointCloud<PointXYZ>::Ptr cloud_big(new PointCloud<PointXYZ>());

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

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(PCL, KdTreeFLANN_radiusSearch)
{
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi(true);
  pcl::oneapi::PointCloudDev<PointXYZ> cloud_dev(cloud);
  kdtree_oneapi.setInputCloud(cloud_dev.makeShared());

  KdTreeFLANN<PointXYZ> kdtree(true);
  kdtree.setInputCloud(cloud);

  double max_dist = 0.25;
  std::vector<pcl::Indices> k_indices;
  std::vector<std::vector<float>> k_distances;
  pcl::oneapi::PointCloudDev<PointXYZ> cloud_big_dev(cloud_big);
  kdtree_oneapi.radiusSearch(
      cloud_big_dev.makeShared(), max_dist, k_indices, k_distances, 100);

  int i = 0;
  for (const auto& point : cloud_big->points) {
    pcl::Indices k_index;
    std::vector<float> k_distance;
    kdtree.radiusSearch(point, max_dist, k_index, k_distance, 100);

    for (int j = 0; j < k_distance.size(); j++) {
      if (k_indices[i][j] != k_index[j]) {
        std::cout << "index failure at i=" << i << " j=" << j << "\n";
        break;
      }
      if (std::abs(k_distances[i][j] - k_distance[j]) > 1e-06) {
        std::cout << "distance failure at i=" << i << " j=" << j << "\n";
        break;
      }
    }
    i++;
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(PCL, KdTreeFLANN_fixedRadiusSearch)
{
  double max_dist = 0.25;

  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud, max_dist);

  KdTreeFLANN<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud);

  std::vector<int32_t> k_indices;
  std::vector<float> k_distances;
  std::vector<int32_t> k_splits;

  kdtree_oneapi.fixedRadiusSearch(cloud_big, k_indices, k_distances, k_splits);

  int i = 0;
  for (const auto& point : cloud_big->points) {
    pcl::Indices k_index;
    std::vector<float> k_distance;
    kdtree.radiusSearch(point, max_dist, k_index, k_distance, 0);

    size_t oneapi_element_size = k_splits[i + 1] - k_splits[i];
    EXPECT_EQ(oneapi_element_size, k_index.size());

    for (auto j = 0; j < k_distance.size(); j++) {
      EXPECT_NEAR(k_distances[k_splits[i] + j], k_distance[j], 1e-06);
    }
    i++;
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(PCL, KdTreeFLANN_knnSearch)
{
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud);
  KdTreeFLANN<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud);
  unsigned int no_of_neighbors = 20;

  std::vector<pcl::Indices> k_indices;
  k_indices.resize(no_of_neighbors);
  std::vector<std::vector<float>> k_distances;
  k_distances.resize(no_of_neighbors);

  kdtree_oneapi.nearestKSearch(cloud_big, no_of_neighbors, k_indices, k_distances);

  int i = 0;
  for (const auto& point : cloud_big->points) {
    pcl::Indices k_index;
    std::vector<float> k_distance;
    kdtree.nearestKSearch(point, no_of_neighbors, k_index, k_distance);
    EXPECT_EQ(k_indices[i].size(), k_index.size());
    EXPECT_EQ(k_distances[i].size(), k_distance.size());

    for (std::size_t j = 0; j < no_of_neighbors; j++) {
      EXPECT_EQ(k_index[j], k_indices[i][j]);
      EXPECT_TRUE(abs(k_distance[j] - k_distances[i][j]) < 1e-8f);
    }
    i++;
  }
}

TEST(PCL, KdTreeFLANN_UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(caller_queue);

  pcl::oneapi::PointCloudDev<PointXYZ> cloud_dev(cloud, &caller_queue);
  kdtree_oneapi.setInputCloud(cloud_dev.makeShared());

  EXPECT_EQ(&kdtree_oneapi.getQueue(), &caller_queue);
}

TEST(PCL, KdTreeFLANN_SupportsInputSmallerThanDefaultLeafSize)
{
  auto small_cloud = pcl::make_shared<PointCloud<PointXYZ>>();
  small_cloud->push_back(PointXYZ{0.0F, 0.0F, 0.0F});
  small_cloud->push_back(PointXYZ{1.0F, 0.0F, 0.0F});
  small_cloud->width = static_cast<std::uint32_t>(small_cloud->size());
  small_cloud->height = 1;

  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  ASSERT_NO_THROW(kdtree_oneapi.setInputCloud(small_cloud));
  std::vector<int> indices(1);
  std::vector<float> distances(1);
  EXPECT_EQ(kdtree_oneapi.nearestKSearch(small_cloud->front(), 1, indices, distances),
            1);
  EXPECT_EQ(indices.front(), 0);
}

TEST(PCL, KdTreeFLANN_FixedRadiusSearchUsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(caller_queue);

  auto cloud_dev =
      pcl::oneapi::PointCloudDev<PointXYZ>(cloud, &caller_queue).makeShared();
  kdtree_oneapi.setInputCloud(cloud_dev, 0.25);

  pcl::oneapi::DeviceArray<int> indices;
  pcl::oneapi::DeviceArray<float> distances;
  pcl::oneapi::DeviceArray<int> splits;
  ASSERT_GE(kdtree_oneapi.fixedRadiusSearch(cloud_dev, indices, distances, splits), 0);

  EXPECT_EQ(&indices.getQueue(), &caller_queue);
  EXPECT_EQ(&distances.getQueue(), &caller_queue);
  EXPECT_EQ(&splits.getQueue(), &caller_queue);
}

TEST(PCL, KdTreeFLANN_knnSearch_native_buffer_2d)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(caller_queue);
  kdtree_oneapi.setInputCloud(cloud);

  KdTreeFLANN<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud);
  unsigned int no_of_neighbors = 20;

  pcl::oneapi::DeviceArray2D<int> k_indices;
  pcl::oneapi::DeviceArray2D<float> k_distances;

  kdtree_oneapi.nearestKSearch(cloud_big, no_of_neighbors, k_indices, k_distances);

  EXPECT_EQ(&k_indices.getQueue(), &caller_queue);
  EXPECT_EQ(&k_distances.getQueue(), &caller_queue);

  int i = 0;
  for (const auto& point : cloud_big->points) {
    pcl::Indices k_index;
    std::vector<float> k_distance;
    kdtree.nearestKSearch(point, no_of_neighbors, k_index, k_distance);

    for (std::size_t j = 0; j < no_of_neighbors; j++) {
      EXPECT_EQ(k_index[j], k_indices[i][j]);
      EXPECT_TRUE(abs(k_distance[j] - k_distances[i][j]) < 1e-8f);
    }
    i++;
  }
}

TEST(PCL, KdTreeFLANN_knnSearch_native_buffer_1d)
{
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setInputCloud(cloud);

  KdTreeFLANN<PointXYZ> kdtree;
  kdtree.setInputCloud(cloud);
  unsigned int no_of_neighbors = 20;

  pcl::oneapi::DeviceArray<int> k_indices;
  pcl::oneapi::DeviceArray<float> k_distances;
  pcl::oneapi::DeviceArray<int> k_splits;

  pcl::oneapi::PointCloudDev<PointXYZ> cloud_big_dev(cloud_big);
  kdtree_oneapi.nearestKSearch(
      cloud_big_dev.makeShared(), no_of_neighbors, k_indices, k_distances, k_splits);

  int i = 0;
  for (const auto& point : cloud_big->points) {
    pcl::Indices k_index;
    std::vector<float> k_distance;
    kdtree.nearestKSearch(point, no_of_neighbors, k_index, k_distance);

    for (std::size_t j = 0; j < no_of_neighbors; j++) {
      EXPECT_EQ(k_index[j], k_indices[k_splits[i] + j]);
      EXPECT_TRUE(abs(k_distance[j] - k_distances[k_splits[i] + j]) < 1e-8f);
    }
    i++;
  }
}

TEST(PCL, KdTreeFLANN_DeviceResidentBuildAndZeroCopyQuery)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  // Build target PointCloudDev in DEVICE_MEMORY (host cannot dereference it)
  auto target_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>();
  target_dev->points.create(cloud->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  target_dev->width = cloud->width;
  target_dev->height = cloud->height;
  target_dev->is_dense = true;
  q.memcpy(
       target_dev->points.ptr(), cloud->points.data(), cloud->size() * sizeof(PointXYZ))
      .wait_and_throw();
  ASSERT_EQ(sycl::get_pointer_type(target_dev->points.ptr(), q.get_context()),
            sycl::usm::alloc::device);

  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(q);
  ASSERT_NO_THROW(kdtree_oneapi.setInputCloud(target_dev));

  // Build CPU reference
  KdTreeFLANN<PointXYZ> kdtree_cpu;
  kdtree_cpu.setInputCloud(cloud);

  const int k = 8;
  const std::size_t num_queries = cloud_big->size();

  // Stage packed float3 queries in DEVICE_MEMORY
  std::vector<float> host_queries(num_queries * 3);
  for (std::size_t i = 0; i < num_queries; ++i) {
    host_queries[3 * i + 0] = (*cloud_big)[i].x;
    host_queries[3 * i + 1] = (*cloud_big)[i].y;
    host_queries[3 * i + 2] = (*cloud_big)[i].z;
  }
  pcl::oneapi::DeviceArray<float> d_queries;
  d_queries.create(num_queries * 3, pcl::oneapi::DEVICE_MEMORY, &q);
  q.memcpy(d_queries.ptr(), host_queries.data(), host_queries.size() * sizeof(float))
      .wait_and_throw();

  // Pre-allocated DEVICE_MEMORY output buffers
  pcl::oneapi::DeviceArray<int> d_indices;
  pcl::oneapi::DeviceArray<float> d_dists;
  d_indices.create(num_queries * k, pcl::oneapi::DEVICE_MEMORY, &q);
  d_dists.create(num_queries * k, pcl::oneapi::DEVICE_MEMORY, &q);
  const int* initial_ind_ptr = d_indices.ptr();
  const float* initial_dist_ptr = d_dists.ptr();

  const int written =
      kdtree_oneapi.nearestKSearch(d_queries.ptr(), num_queries, k, d_indices, d_dists);
  EXPECT_EQ(written, static_cast<int>(num_queries * k));
  EXPECT_EQ(d_indices.ptr(), initial_ind_ptr);
  EXPECT_EQ(d_dists.ptr(), initial_dist_ptr);

  std::vector<int> h_indices(num_queries * k);
  std::vector<float> h_dists(num_queries * k);
  q.memcpy(h_indices.data(), d_indices.ptr(), h_indices.size() * sizeof(int))
      .wait_and_throw();
  q.memcpy(h_dists.data(), d_dists.ptr(), h_dists.size() * sizeof(float))
      .wait_and_throw();

  for (std::size_t i = 0; i < num_queries; ++i) {
    pcl::Indices ref_idx;
    std::vector<float> ref_dist;
    kdtree_cpu.nearestKSearch((*cloud_big)[i], k, ref_idx, ref_dist);
    for (int j = 0; j < k; ++j) {
      EXPECT_NEAR(h_dists[i * k + j], ref_dist[j], 1e-6f);
      if (std::abs(h_dists[i * k + j] - ref_dist[j]) < 1e-7f) {
        // Distances can tie on the regular grid; verify returned index is at matching
        // distance
        const auto& p = (*cloud)[h_indices[i * k + j]];
        const auto& qp = (*cloud_big)[i];
        const float dx = p.x - qp.x;
        const float dy = p.y - qp.y;
        const float dz = p.z - qp.z;
        EXPECT_NEAR(dx * dx + dy * dy + dz * dz, ref_dist[j], 1e-6f);
      }
    }
  }

  // Re-run with a smaller query count and verify zero reallocation
  const std::size_t half_queries = num_queries / 2;
  const int written_half = kdtree_oneapi.nearestKSearch(
      d_queries.ptr(), half_queries, k, d_indices, d_dists);
  EXPECT_EQ(written_half, static_cast<int>(half_queries * k));
  EXPECT_EQ(d_indices.ptr(), initial_ind_ptr);
  EXPECT_EQ(d_dists.ptr(), initial_dist_ptr);
}

TEST(PCL, KdTreeFLANN_DeviceTransformAndStridedPointXYZI)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  // Build PointXYZI cloud (sizeof == 32, non-float4 stride) in DEVICE_MEMORY
  auto cloud_xyzi = pcl::make_shared<PointCloud<PointXYZI>>();
  cloud_xyzi->reserve(cloud->size());
  for (std::size_t i = 0; i < cloud->size(); ++i) {
    PointXYZI pt;
    pt.x = (*cloud)[i].x;
    pt.y = (*cloud)[i].y;
    pt.z = (*cloud)[i].z;
    pt.intensity = static_cast<float>(i);
    cloud_xyzi->push_back(pt);
  }
  cloud_xyzi->width = static_cast<std::uint32_t>(cloud_xyzi->size());
  cloud_xyzi->height = 1;
  cloud_xyzi->is_dense = true;

  auto target_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZI>>();
  target_dev->points.create(cloud_xyzi->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  target_dev->width = cloud_xyzi->width;
  target_dev->height = cloud_xyzi->height;
  target_dev->is_dense = true;
  q.memcpy(target_dev->points.ptr(),
           cloud_xyzi->points.data(),
           cloud_xyzi->size() * sizeof(PointXYZI))
      .wait_and_throw();

  pcl::oneapi::KdTreeFLANN<PointXYZI> kdtree_oneapi;
  kdtree_oneapi.setQueue(q);
  ASSERT_NO_THROW(kdtree_oneapi.setInputCloud(target_dev));

  // Source cloud in DEVICE_MEMORY
  auto source_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZI>>();
  source_dev->points.create(cloud_xyzi->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  source_dev->width = cloud_xyzi->width;
  source_dev->height = cloud_xyzi->height;
  source_dev->is_dense = true;
  q.memcpy(source_dev->points.ptr(),
           cloud_xyzi->points.data(),
           cloud_xyzi->size() * sizeof(PointXYZI))
      .wait_and_throw();

  Eigen::Affine3f tf = Eigen::Affine3f::Identity();
  tf.translation() << 0.03f, -0.02f, 0.015f;
  tf.rotate(Eigen::AngleAxisf(0.15f, Eigen::Vector3f::UnitZ()));

  // Transform directly into packed DEVICE_MEMORY float* buffer
  pcl::oneapi::DeviceArray<float> d_transformed;
  d_transformed.create(source_dev->size() * 3, pcl::oneapi::DEVICE_MEMORY, &q);
  pcl::oneapi::transformPointCloud(*source_dev, d_transformed.ptr(), tf, q)
      .wait_and_throw();

  pcl::oneapi::DeviceArray<int> d_indices;
  pcl::oneapi::DeviceArray<float> d_dists;
  const int k = 1;
  ASSERT_EQ(kdtree_oneapi.nearestKSearch(
                d_transformed.ptr(), source_dev->size(), k, d_indices, d_dists),
            static_cast<int>(source_dev->size()));
  // Auto-allocated outputs should match DEVICE_MEMORY of d_transformed
  EXPECT_EQ(sycl::get_pointer_type(d_indices.ptr(), q.get_context()),
            sycl::usm::alloc::device);
  EXPECT_EQ(sycl::get_pointer_type(d_dists.ptr(), q.get_context()),
            sycl::usm::alloc::device);

  // Also test PointCloudDev -> PointCloudDev transform + PointCloudDevConstPtr query
  auto transformed_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZI>>();
  pcl::oneapi::transformPointCloud(*source_dev, *transformed_dev, tf, q)
      .wait_and_throw();
  pcl::oneapi::DeviceArray<int> d_indices_cloud;
  pcl::oneapi::DeviceArray<float> d_dists_cloud;
  ASSERT_EQ(
      kdtree_oneapi.nearestKSearch(transformed_dev, k, d_indices_cloud, d_dists_cloud),
      static_cast<int>(source_dev->size()));

  // Verify against CPU transformPointCloud + KdTreeFLANN
  PointCloud<PointXYZI> cpu_transformed;
  pcl::transformPointCloud(*cloud_xyzi, cpu_transformed, tf);
  KdTreeFLANN<PointXYZI> kdtree_cpu;
  kdtree_cpu.setInputCloud(cloud_xyzi);

  std::vector<float> h_dists(source_dev->size());
  std::vector<float> h_dists_cloud(source_dev->size());
  std::vector<PointXYZI> h_pts(source_dev->size());
  q.memcpy(h_dists.data(), d_dists.ptr(), h_dists.size() * sizeof(float))
      .wait_and_throw();
  q.memcpy(
       h_dists_cloud.data(), d_dists_cloud.ptr(), h_dists_cloud.size() * sizeof(float))
      .wait_and_throw();
  q.memcpy(
       h_pts.data(), transformed_dev->points.ptr(), h_pts.size() * sizeof(PointXYZI))
      .wait_and_throw();

  for (std::size_t i = 0; i < source_dev->size(); ++i) {
    pcl::Indices ref_idx(1);
    std::vector<float> ref_dist(1);
    kdtree_cpu.nearestKSearch(cpu_transformed[i], 1, ref_idx, ref_dist);
    EXPECT_NEAR(h_dists[i], ref_dist[0], 1e-5f);
    EXPECT_NEAR(h_dists_cloud[i], ref_dist[0], 1e-5f);
    EXPECT_FLOAT_EQ(h_pts[i].intensity, static_cast<float>(i));
  }
}

TEST(PCL, KdTreeFLANN_DeviceQueryRemapsIndicesAndValidatesArgs)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  // Build tree with a non-identity index subset
  auto subset = pcl::make_shared<pcl::Indices>();
  for (int i = 10; i < 60; i += 2) {
    subset->push_back(i);
  }
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(q);
  kdtree_oneapi.setInputCloud(cloud, subset);

  KdTreeFLANN<PointXYZ> kdtree_cpu;
  kdtree_cpu.setInputCloud(cloud, subset);

  // Query with adopted caller-owned USM
  const std::size_t n = 10;
  float* raw_q = sycl::malloc_shared<float>(n * 3, q);
  int* raw_ind = sycl::malloc_shared<int>(n, q);
  float* raw_dist = sycl::malloc_shared<float>(n, q);
  for (std::size_t i = 0; i < n; ++i) {
    const auto& p = (*cloud)[(*subset)[i]];
    raw_q[3 * i + 0] = p.x;
    raw_q[3 * i + 1] = p.y;
    raw_q[3 * i + 2] = p.z;
  }

  pcl::oneapi::DeviceArray<int> adopted_ind;
  pcl::oneapi::DeviceArray<float> adopted_dist;
  adopted_ind.adopt(raw_ind, n, q);
  adopted_dist.adopt(raw_dist, n, q);

  EXPECT_EQ(kdtree_oneapi.nearestKSearch(raw_q, n, 1, adopted_ind, adopted_dist),
            static_cast<int>(n));
  EXPECT_EQ(adopted_ind.ptr(), raw_ind);
  EXPECT_EQ(adopted_dist.ptr(), raw_dist);

  for (std::size_t i = 0; i < n; ++i) {
    EXPECT_EQ(raw_ind[i], (*subset)[i]);
    EXPECT_NEAR(raw_dist[i], 0.0f, 1e-6f);
  }

  // Invalid stride throws
  EXPECT_THROW(kdtree_oneapi.nearestKSearch(raw_q, n, 1, raw_ind, raw_dist, 8),
               std::invalid_argument);
  EXPECT_THROW(kdtree_oneapi.nearestKSearch(raw_q, n, 1, raw_ind, raw_dist, 14),
               std::invalid_argument);
  // Empty / k<=0 returns 0
  EXPECT_EQ(kdtree_oneapi.nearestKSearch(raw_q, 0, 1, raw_ind, raw_dist), 0);
  EXPECT_EQ(kdtree_oneapi.nearestKSearch(raw_q, n, 0, raw_ind, raw_dist), 0);

  sycl::free(raw_q, q);
  sycl::free(raw_ind, q);
  sycl::free(raw_dist, q);
}

TEST(PCL, KdTreeFLANN_AsyncEventChainingOutOfOrderQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  // Explicitly out-of-order queue to verify sycl::event dependency chaining
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  auto target_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>();
  target_dev->points.create(cloud->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  target_dev->width = cloud->width;
  target_dev->height = cloud->height;
  target_dev->is_dense = true;
  q.memcpy(
       target_dev->points.ptr(), cloud->points.data(), cloud->size() * sizeof(PointXYZ))
      .wait_and_throw();

  auto source_dev = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>();
  source_dev->points.create(cloud_big->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  source_dev->width = cloud_big->width;
  source_dev->height = cloud_big->height;
  source_dev->is_dense = true;
  sycl::event upload_ev = q.memcpy(source_dev->points.ptr(),
                                   cloud_big->points.data(),
                                   cloud_big->size() * sizeof(PointXYZ));

  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(q);
  kdtree_oneapi.setInputCloud(target_dev);

  Eigen::Affine3f tf = Eigen::Affine3f::Identity();
  tf.translation() << 0.04f, -0.02f, 0.01f;
  tf.rotate(Eigen::AngleAxisf(0.12f, Eigen::Vector3f::UnitZ()));

  const std::size_t n = cloud_big->size();
  const int k = 4;
  pcl::oneapi::DeviceArray<float> d_queries;
  d_queries.create(n * 3, pcl::oneapi::DEVICE_MEMORY, &q);
  pcl::oneapi::DeviceArray<int> d_indices;
  d_indices.create(n * k, pcl::oneapi::DEVICE_MEMORY, &q);
  pcl::oneapi::DeviceArray<float> d_dists;
  d_dists.create(n * k, pcl::oneapi::DEVICE_MEMORY, &q);

  // Chain: upload_ev -> transformPointCloud -> nearestKSearchAsync -> D2H copy
  // with ZERO intermediate host waits!
  sycl::event tf_ev = pcl::oneapi::transformPointCloud(
      *source_dev, d_queries.ptr(), tf, q, 0, {upload_ev});
  sycl::event knn_ev = kdtree_oneapi.nearestKSearchAsync(
      d_queries.ptr(), n, k, d_indices, d_dists, 0, {tf_ev});

  std::vector<float> h_dists(n * k);
  q.memcpy(h_dists.data(), d_dists.ptr(), h_dists.size() * sizeof(float), {knn_ev})
      .wait_and_throw();

  PointCloud<PointXYZ> cpu_transformed;
  pcl::transformPointCloud(*cloud_big, cpu_transformed, tf);
  KdTreeFLANN<PointXYZ> kdtree_cpu;
  kdtree_cpu.setInputCloud(cloud);

  for (std::size_t i = 0; i < n; ++i) {
    pcl::Indices ref_idx(k);
    std::vector<float> ref_dist(k);
    kdtree_cpu.nearestKSearch(cpu_transformed[i], k, ref_idx, ref_dist);
    for (int j = 0; j < k; ++j) {
      EXPECT_NEAR(h_dists[i * k + j], ref_dist[j], 1e-5f);
    }
  }
}

namespace {
struct alignas(16) CustomLidarPoint {
  PCL_ADD_POINT4D;
  float intensity;
  double timestamp;
  std::uint16_t ring;
};
} // namespace

TEST(PCL, KdTreeFLANN_CustomStridedLidarPointStruct)
{
  static_assert(sizeof(CustomLidarPoint) % sizeof(float) == 0);
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  const std::size_t n = cloud->size();
  std::vector<CustomLidarPoint> h_target(n);
  for (std::size_t i = 0; i < n; ++i) {
    h_target[i].x = (*cloud)[i].x;
    h_target[i].y = (*cloud)[i].y;
    h_target[i].z = (*cloud)[i].z;
    h_target[i].intensity = static_cast<float>(i);
    h_target[i].timestamp = 1000.0 + 1e-6 * static_cast<double>(i);
    h_target[i].ring = static_cast<std::uint16_t>(i % 64);
  }

  CustomLidarPoint* d_target = sycl::malloc_device<CustomLidarPoint>(n, q);
  ASSERT_NE(d_target, nullptr);
  q.memcpy(d_target, h_target.data(), n * sizeof(CustomLidarPoint)).wait_and_throw();

  // Build precompiled KdTreeFLANN<PointXYZ> directly from CustomLidarPoint* USM
  pcl::oneapi::KdTreeFLANN<PointXYZ> kdtree_oneapi;
  kdtree_oneapi.setQueue(q);
  ASSERT_NO_THROW(kdtree_oneapi.setInputCloud(
      reinterpret_cast<const float*>(d_target), n, sizeof(CustomLidarPoint)));

  // Query directly with CustomLidarPoint* USM via nearestKSearchAsync
  pcl::oneapi::DeviceArray<int> d_indices;
  pcl::oneapi::DeviceArray<float> d_dists;
  d_indices.create(n, pcl::oneapi::DEVICE_MEMORY, &q);
  d_dists.create(n, pcl::oneapi::DEVICE_MEMORY, &q);

  sycl::event ev =
      kdtree_oneapi.nearestKSearchAsync(reinterpret_cast<const float*>(d_target),
                                        n,
                                        1,
                                        d_indices,
                                        d_dists,
                                        sizeof(CustomLidarPoint));

  std::vector<int> h_indices(n);
  std::vector<float> h_dists(n);
  sycl::event c1 = q.memcpy(h_indices.data(), d_indices.ptr(), n * sizeof(int), {ev});
  sycl::event c2 = q.memcpy(h_dists.data(), d_dists.ptr(), n * sizeof(float), {ev});
  c1.wait_and_throw();
  c2.wait_and_throw();

  for (std::size_t i = 0; i < n; ++i) {
    EXPECT_EQ(h_indices[i], static_cast<int>(i));
    EXPECT_NEAR(h_dists[i], 0.0f, 1e-6f);
  }

  EXPECT_THROW(
      kdtree_oneapi.setInputCloud(reinterpret_cast<const float*>(d_target), n, 8),
      std::invalid_argument);

  sycl::free(d_target, q);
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

  init();
  return (RUN_ALL_TESTS());
}
/* ]--- */
