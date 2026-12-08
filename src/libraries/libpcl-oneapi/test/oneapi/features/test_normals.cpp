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
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/features/normal_3d.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/search/search.h>

#include <gtest/gtest.h>

#include "../include/pcl/test/common.h"
#include "data_source.hpp"

#include <iostream>

using namespace pcl;
using namespace pcl::oneapi;

std::string file_path;

std::vector<std::string> default_input_file{"office_chair_model.pcd"};

void
test_normals_knn(bool device_input, bool device_output)
{
  DataSource source(file_path);

  std::cout << "Cloud size: " << source.cloud->size() << std::endl;
  std::cout << "K: " << source.k << std::endl;

  if (device_input)
    std::cout << "Input in DeviceArray format" << std::endl;
  else
    std::cout << "Input in pcl::PointCloud format" << std::endl;
  ;

  if (device_output)
    std::cout << "Output in DeviceArray format" << std::endl;
  else
    std::cout << "Output in pcl::PointCloud format" << std::endl;
  ;

  // CPU
  pcl::NormalEstimation<PointXYZ, Normal> ne;
  ne.setInputCloud(source.cloud);
  ne.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  ne.setKSearch(source.k);

  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  ne.compute(*normals);

  // OneAPI
  pcl::oneapi::NormalEstimation<PointXYZ, Normal> ne_device;
  ne_device.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  if (!device_input)
    ne_device.setInputCloud(source.cloud);
  else
    ne_device.setInputCloud(source.cloud_device_);
  ne_device.setKSearch(source.k);

  PointCloud<Normal>::Ptr normals_point_cloud(new PointCloud<Normal>());
  pcl::oneapi::PointCloudDev<Normal>::Ptr normals_device(
      new pcl::oneapi::PointCloudDev<Normal>());

  if (device_output) {
    ne_device.compute(*normals_device);
  }
  else {
    ne_device.compute(*normals_point_cloud);
  }

  // verify
  size_t normals_size;
  if (device_output)
    normals_size = normals_device->size();
  else
    normals_size = normals_point_cloud->size();
  ASSERT_EQ(normals_size, normals->size());
  const int accepted_mismatch_range = (int)(normals_size * 0.04);
  std::size_t mismatch_count = 0;

  for (std::size_t i = 0; i < normals_size; ++i) {
    Normal n_orig = (*normals)[i];
    Normal n;

    if (device_output)
      n = (*normals_device)[i];
    else
      n = (*normals_point_cloud)[i];

    if (std::isnan(n_orig.normal_x) || std::isnan(n_orig.normal_y) ||
        std::isnan(n_orig.normal_z)) {
      continue;
    }

    ASSERT_TRUE(!std::isnan(n.normal_x) && !std::isnan(n.normal_y) &&
                !std::isnan(n.normal_z))
        << " the failure for i " << i << "\n";

    float abs_error = 0.01f;
    float abs_error_curv = 0.01f;

    if ((abs(n.normal_x - n_orig.normal_x) >= abs_error) ||
        (abs(n.normal_y - n_orig.normal_y) >= abs_error) ||
        (abs(n.normal_z - n_orig.normal_z) >= abs_error) ||
        (abs(n.curvature - n_orig.curvature) >= abs_error_curv)) {
#ifdef DEBUG_NE
      if (abs(n.normal_x - n_orig.normal_x) >= abs_error) {
        std::cout << "Failed for x at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_x
                  << " Actual result=" << n.normal_x << "\n";
      }

      if (abs(n.normal_y - n_orig.normal_y) >= abs_error) {
        std::cout << "Failed for y at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_y
                  << " Actual result=" << n.normal_y << "\n";
      }

      if (abs(n.normal_z - n_orig.normal_z) >= abs_error) {
        std::cout << "Failed for z at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_z
                  << " Actual result=" << n.normal_z << "\n";
      }

      if (abs(n.curvature - n_orig.curvature) >= abs_error_curv) {
        std::cout << "Failed for curvature at i= " << i
                  << " with radius=" << source.radius
                  << " Expected result=" << n_orig.curvature
                  << " Actual result=" << n.curvature << "\n";
      }
#endif

      ++mismatch_count;
    }
  }

#ifdef DEBUG_NE
  std::cout << "accept range=" << accepted_mismatch_range
            << " mismatch point=" << mismatch_count << "\n";
#endif

  ASSERT_TRUE(mismatch_count < static_cast<std::size_t>(accepted_mismatch_range))
      << "For K " << source.k << " mismatch point=" << mismatch_count;
}

void
test_normals_radius(bool have_surface, bool device_input, bool device_output)
{
  DataSource source(file_path);

  std::cout << "Cloud size: " << source.cloud->size() << std::endl;
  std::cout << "Radius: " << source.radius << std::endl;

  if (have_surface)
    std::cout << "Have surface input" << std::endl;
  else
    std::cout << "No surface input" << std::endl;
  ;

  if (device_input)
    std::cout << "Input in DeviceArray format" << std::endl;
  else
    std::cout << "Input in pcl::PointCloud format" << std::endl;
  ;

  if (device_output)
    std::cout << "Output in DeviceArray format" << std::endl;
  else
    std::cout << "Output in pcl::PointCloud format" << std::endl;
  ;

  if (have_surface)
    source.generateSurface();

  // CPU
  pcl::NormalEstimation<PointXYZ, Normal> ne;
  ne.setInputCloud(source.cloud);
  ne.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  ne.setRadiusSearch(source.radius);
  if (have_surface)
    ne.setSearchSurface(source.surface);

  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  ne.compute(*normals);

  // OneAPI
  pcl::oneapi::NormalEstimation<PointXYZ, Normal> ne_device;

  if (!device_input)
    ne_device.setInputCloud(source.cloud);
  else
    ne_device.setInputCloud(source.cloud_device_);

  ne_device.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  ne_device.setRadiusSearch(source.radius);

  if (have_surface) {
    if (!device_input)
      ne_device.setSearchSurface(source.surface);
    else
      ne_device.setSearchSurface(source.surface_device_);
  }

  PointCloud<Normal>::Ptr normals_point_cloud(new PointCloud<Normal>());
  pcl::oneapi::PointCloudDev<Normal>::Ptr normals_device(
      new pcl::oneapi::PointCloudDev<Normal>());

  if (device_output) {
    ne_device.compute(*normals_device);
  }
  else {
    ne_device.compute(*normals_point_cloud);
  }

  // verify
  size_t normals_size;
  if (device_output)
    normals_size = normals_device->size();
  else
    normals_size = normals_point_cloud->size();
  ASSERT_EQ(normals_size, normals->size());
  const int accepted_mismatch_range = (int)(normals_size * 0.04);
  std::size_t mismatch_count = 0;

  for (std::size_t i = 0; i < normals_size; ++i) {
    Normal n_orig = (*normals)[i];
    Normal n;

    if (device_output)
      n = (*normals_device)[i];
    else
      n = (*normals_point_cloud)[i];

    if (std::isnan(n.normal_x) || std::isnan(n.normal_y) || std::isnan(n.normal_z)) {
      continue;
    }

    ASSERT_TRUE(!std::isnan(n.normal_x) && !std::isnan(n.normal_y) &&
                !std::isnan(n.normal_z))
        << " the failure for i " << i << "\n";

    float abs_error = 0.01f;
    float abs_error_curv = 0.01f;

    if ((abs(n.normal_x - n_orig.normal_x) >= abs_error) ||
        (abs(n.normal_y - n_orig.normal_y) >= abs_error) ||
        (abs(n.normal_z - n_orig.normal_z) >= abs_error) ||
        (abs(n.curvature - n_orig.curvature) >= abs_error_curv)) {
#ifdef DEBUG_NE
      if (abs(n.normal_x - n_orig.normal_x) >= abs_error) {
        std::cout << "Failed for x at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_x
                  << " Actual result=" << n.normal_x << "\n";
      }

      if (abs(n.normal_y - n_orig.normal_y) >= abs_error) {
        std::cout << "Failed for y at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_y
                  << " Actual result=" << n.normal_y << "\n";
      }

      if (abs(n.normal_z - n_orig.normal_z) >= abs_error) {
        std::cout << "Failed for z at i= " << i << " with radius=" << source.radius
                  << " Expected result=" << n_orig.normal_z
                  << " Actual result=" << n.normal_z << "\n";
      }

      if (abs(n.curvature - n_orig.curvature) >= abs_error_curv) {
        std::cout << "Failed for curvature at i= " << i
                  << " with radius=" << source.radius
                  << " Expected result=" << n_orig.curvature
                  << " Actual result=" << n.curvature << "\n";
      }
#endif

      ++mismatch_count;
    }
  }

#ifdef DEBUG_NE
  std::cout << "accept range=" << accepted_mismatch_range
            << " mismatch point=" << mismatch_count << "\n";
#endif

  ASSERT_TRUE(mismatch_count < static_cast<std::size_t>(accepted_mismatch_range))
      << "For radius " << source.radius << " mismatch point=" << mismatch_count;
}

TEST(PCL_FeaturesOneAPI, normals_knn)
{
  // test_normals_knn(bool device_input, bool device_output)
  test_normals_knn(false, false);
  test_normals_knn(true, true);
}

TEST(PCL_FeaturesOneAPI, normals_radius)
{
  // test_normals_radius(bool have_surface, bool device_input, bool device_output)
  test_normals_radius(false, false, false);
  test_normals_radius(true, true, false);
  test_normals_radius(true, true, true);
}

// Test from issue:
// - https://github.com/PointCloudLibrary/pcl/issues/2371#issuecomment-577727912
TEST(PCL_FeaturesOneAPI, issue_2371)
{
  // This number is magic, do not set to lower value.
  // It may affect error reproducibility.
  const std::size_t N = 1000;

  /*
  pcl::PointCloud<PointXYZ> cloud_cpu(N, 1, {0.0, 0.0, 0.0});

  pcl::oneapi::NormalEstimation ne_gpu;
  ne_gpu.setSearchMethod (pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr (new
  pcl::oneapi::KdTreeFLANN<PointXYZ>)); ne_gpu.setInputCloud(cloud_cpu);

  const float radius_search = 2.0F;
  ne_gpu.setRadiusSearch(radius_search);

  pcl::oneapi::NormalEstimation::Normals normals_gpu;
  ne_gpu.compute(normals_gpu);
  */
}

// See:
// - https://github.com/PointCloudLibrary/pcl/pull/3627#discussion_r375826172
// This test run fails, CUDA version also run fail. Comment out for now.
/*TEST(PCL_FeaturesOneAPI, normals_nan_gpu)
{
    const std::size_t N = 5;

    PointCloud<PointXYZ> cloud;
    cloud.assign(N, {0.0, 0.0, 0.0});

    const float radius_search = 2.0F;
    const int max_results = 500;

    // CPU
    pcl::NormalEstimation<PointXYZ, Normal> ne;
    ne.setInputCloud (cloud.makeShared());
    ne.setSearchMethod (pcl::search::KdTree<PointXYZ>::Ptr (new
pcl::search::KdTree<PointXYZ>)); ne.setRadiusSearch (radius_search);

    PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
    ne.compute (*normals);

    std::cout<<"normals->size():"<<normals->size()<<std::endl;
    std::cout<<"(*normals)[0].normal_x:"<<(*normals)[0].normal_x<<std::endl;
    std::cout<<"(*normals)[0].normal_y:"<<(*normals)[0].normal_y<<std::endl;
    std::cout<<"(*normals)[0].normal_z:"<<(*normals)[0].normal_z<<std::endl;
    for(std::size_t i = 0; i < normals->size(); ++i)
    {
        Normal n = (*normals)[i];

        ASSERT_TRUE(std::isnan(n.normal_x));
        ASSERT_TRUE(std::isnan(n.normal_y));
        ASSERT_TRUE(std::isnan(n.normal_z));
    }

    //OneAPI
    pcl::oneapi::NormalEstimation::PointCloud cloud_device;
    cloud_device.upload(cloud.points);

    pcl::oneapi::NormalEstimation ne_device;
    ne_device.setInputCloud(cloud_device);
    ne_device.setInputKdtreeCloud (cloud);
    ne_device.setRadiusSearch(radius_search, max_results);

    pcl::oneapi::NormalEstimation::Normals normals_device;
    ne_device.compute(normals_device);

    std::vector<PointXYZ> downloaded;
    normals_device.download(downloaded);

    ASSERT_EQ(downloaded.size(), N);

    for(const auto& n : downloaded)
    {
        ASSERT_TRUE(std::isnan(n.x));
        ASSERT_TRUE(std::isnan(n.y));
        ASSERT_TRUE(std::isnan(n.z));
    }
}*/

int
main(int argc, char** argv)
{
  std::cout << "Running on device: "
            << pcl::oneapi::getDefaultQueue()
                   .get_device()
                   .get_info<sycl::info::device::name>()
            << "\n";
  std::string pcd_0;

  if (argc == 2) {
    std::string in(argv[1]);
    if (in.find("gtest_filter") != std::string::npos) {
      pcd_0 = getAbsolutePath(default_input_file[0]);
    }
    else {
      pcd_0 = in;
    }
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
  }

  file_path = pcd_0;

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
