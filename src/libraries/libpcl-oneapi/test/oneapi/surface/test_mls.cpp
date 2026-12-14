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

// #define DEBUG_MLS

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
compare_result(pcl::PointCloud<pcl::PointNormal>& a,
               pcl::PointCloud<pcl::PointNormal>& b,
               float radius,
               float precision)
{
  ASSERT_TRUE(a.size() == b.size())
      << "For radius=" << radius << " expected size=" << a.size()
      << " actual size=" << b.size() << "\n";

  const int accepted_mismatch_range = (int)(a.size() * 0.03);

  std::vector<std::pair<sycl::float4, sycl::float4>> mismatch_pair;

  // Verification
  for (int i = 0; i < a.size(); ++i) {
    if ((abs(a[i].normal_x - b[i].normal_x) >= precision) ||
        (abs(a[i].normal_y - b[i].normal_y) >= precision) ||
        (abs(a[i].normal_z - b[i].normal_z) >= precision) ||
        (abs(a[i].curvature - b[i].curvature) >= precision)) {
#ifdef DEBUG_MLS
      if (abs(a[i].normal_x - b[i].normal_x) >= precision) {
        std::cout << "Failed for x at i= " << i << " with radius=" << radius
                  << " Expected result=" << a[i].normal_x
                  << " Actual result=" << b[i].normal_x << "\n";
      }

      if (abs(a[i].normal_y - b[i].normal_y) >= precision) {
        std::cout << "Failed for y at i= " << i << " with radius=" << radius
                  << " Expected result=" << a[i].normal_y
                  << " Actual result=" << b[i].normal_y << "\n";
      }

      if (abs(a[i].normal_z - b[i].normal_z) >= precision) {
        std::cout << "Failed for z at i= " << i << " with radius=" << radius
                  << " Expected result=" << a[i].normal_z
                  << " Actual result=" << b[i].normal_z << "\n";
      }

      if (abs(a[i].curvature - b[i].curvature) >= precision) {
        std::cout << "Failed for curvature at i= " << i << " with radius=" << radius
                  << " Expected result=" << a[i].curvature
                  << " Actual result=" << b[i].curvature << "\n";
      }
#endif

      sycl::float4 expectedResult = {
          a[i].normal_x, a[i].normal_y, a[i].normal_z, a[i].curvature};
      sycl::float4 actualResult = {
          b[i].normal_x, b[i].normal_y, b[i].normal_z, b[i].curvature};

      auto it = std::find_if(mismatch_pair.begin(),
                             mismatch_pair.end(),
                             [&expectedResult, &actualResult](
                                 const std::pair<sycl::float4, sycl::float4>& element) {
                               return ((element.first.x() == expectedResult.x()) &&
                                       (element.first.y() == expectedResult.y()) &&
                                       (element.first.z() == expectedResult.z()) &&
                                       (element.first.w() == expectedResult.w()) &&
                                       (element.second.x() == actualResult.x()) &&
                                       (element.second.y() == actualResult.y()) &&
                                       (element.second.z() == actualResult.z()) &&
                                       (element.second.w() == actualResult.w()));
                             });

      if (it == mismatch_pair.end()) {
        mismatch_pair.push_back(
            std::pair<sycl::float4, sycl::float4>(expectedResult, actualResult));
      }
    }
  }

  ASSERT_TRUE(mismatch_pair.size() < accepted_mismatch_range)
      << "For radius " << radius << " mismatch point=" << mismatch_pair.size();

#ifdef DEBUG_MLS
  std::cout << "accept range=" << accepted_mismatch_range
            << " misatch point=" << mismatch_pair.size() << "\n";
#endif
}

TEST(PCL_ONEAPI_MLS, test_radius_configuration)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::vector<float> order = config_node["polynomial_order"].as<std::vector<float>>();

  // Setup for original version
  mls.setProjectionMethod(pcl::MLSResult::NONE);

  // Setup for oneapi version
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::NONE);

  for (int m = 0; m < order.size(); m++) {
    mls.setPolynomialOrder(order.at(m));
    mls_oneapi.setPolynomialOrder(order.at(m));

    for (int i = 0; i < radius.size(); i++) {
      mls.setSearchRadius(radius.at(i));
      mls.process(mls_points);
      mls_oneapi.setSearchRadius(radius.at(i));
      mls_oneapi.process(mls_points_oneapi);

      compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-02);
    }
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_normal_simple)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();

  // Setup for original version
  mls.setProjectionMethod(pcl::MLSResult::SIMPLE);
  mls.setPolynomialOrder(2);

  // Setup for oneapi version
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::SIMPLE);
  mls_oneapi.setPolynomialOrder(2);

  for (int i = 0; i < radius.size(); i++) {
    mls.setSearchRadius(radius.at(i));
    mls.process(mls_points);
    mls_oneapi.setSearchRadius(radius.at(i));
    mls_oneapi.process(mls_points_oneapi);

    compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-01);
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_normal_orthogonal)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();

  // Setup for original version
  mls.setProjectionMethod(pcl::MLSResult::ORTHOGONAL);
  mls.setPolynomialOrder(2);

  // Setup for oneapi version
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::ORTHOGONAL);
  mls_oneapi.setPolynomialOrder(2);

  for (int i = 0; i < radius.size(); i++) {
    mls.setSearchRadius(radius.at(i));
    mls.process(mls_points);
    mls_oneapi.setSearchRadius(radius.at(i));
    mls_oneapi.process(mls_points_oneapi);

    compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-01);
  }
}

TEST(PCL_ONEAPI_MLS, UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> smoothing;
  smoothing.setQueue(caller_queue);
  smoothing.setInputCloud(cloud_ptr);
  smoothing.setSearchRadius(0.1);

  pcl::PointCloud<pcl::PointNormal> output;
  smoothing.process(output);

  ASSERT_TRUE(smoothing.getSearchMethod());
  EXPECT_EQ(&smoothing.getQueue(), &caller_queue);
  EXPECT_EQ(&smoothing.getSearchMethod()->getQueue(), &caller_queue);
  EXPECT_EQ(&smoothing.getInputCloud()->points.getQueue(), &caller_queue);
}

TEST(PCL_ONEAPI_MLS, test_projection_sample_local_plane_simple)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::vector<float> upsampling_radius =
      config_node["upsampling_radius"].as<std::vector<float>>();
  std::vector<float> upsampling_step =
      config_node["upsampling_step"].as<std::vector<float>>();

  // Setup for original version
  /* pcl mls have bug to reuse mls object for this test.  Create a new object */
  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mlsThisTest;
  mlsThisTest.setComputeNormals(true);
  mlsThisTest.setInputCloud(cloud_ptr);
  mlsThisTest.setSearchMethod(tree);
  mlsThisTest.setPolynomialOrder(2);
  mlsThisTest.setProjectionMethod(pcl::MLSResult::SIMPLE);
  mlsThisTest.setUpsamplingMethod(
      pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::SAMPLE_LOCAL_PLANE);

  // Setup for oneapi version
  mls_oneapi.setPolynomialOrder(2);
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::SIMPLE);
  mls_oneapi.setUpsamplingMethod(
      pcl::oneapi::MovingLeastSquares<pcl::PointXYZ,
                                      pcl::PointNormal>::SAMPLE_LOCAL_PLANE);

  for (int i = 0; i < radius.size(); i++) {
    mlsThisTest.setSearchRadius(radius.at(i));
    mls_oneapi.setSearchRadius(radius.at(i));

    for (int s = 0; s < upsampling_step.size(); s++) {
      mlsThisTest.setUpsamplingRadius(upsampling_radius.at(s));
      mlsThisTest.setUpsamplingStepSize(upsampling_step.at(s));
      mls_oneapi.setUpsamplingRadius(upsampling_radius.at(s));
      mls_oneapi.setUpsamplingStepSize(upsampling_step.at(s));

      mlsThisTest.process(mls_points);
      mls_oneapi.process(mls_points_oneapi);

      compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-01);
    }
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_random_uniform_density_simple)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::vector<int> point_density = config_node["point_density"].as<std::vector<int>>();

  // Setup for original version
  mls.setPolynomialOrder(2);
  mls.setProjectionMethod(pcl::MLSResult::SIMPLE);
  mls.setUpsamplingMethod(
      pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::RANDOM_UNIFORM_DENSITY);

  // Setup for oneapi version
  mls_oneapi.setPolynomialOrder(2);
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::SIMPLE);
  mls_oneapi.setUpsamplingMethod(
      pcl::oneapi::MovingLeastSquares<pcl::PointXYZ,
                                      pcl::PointNormal>::RANDOM_UNIFORM_DENSITY);

  for (int i = 0; i < radius.size(); i++) {
    mls.setSearchRadius(radius.at(i));
    mls_oneapi.setSearchRadius(radius.at(i));

    for (int s = 0; s < point_density.size(); s++) {
      mls.setPointDensity(point_density.at(s));
      mls_oneapi.setPointDensity(point_density.at(s));

      mls.process(mls_points);
      mls_oneapi.process(mls_points_oneapi);

      /* Can't compare result as no API to set the random seed #
       * compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-02);
       */
    }
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_random_uniform_density_orthogonal)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::vector<int> point_density = config_node["point_density"].as<std::vector<int>>();

  mls.setProjectionMethod(pcl::MLSResult::ORTHOGONAL);
  mls.setUpsamplingMethod(
      pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::RANDOM_UNIFORM_DENSITY);

  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::ORTHOGONAL);
  mls_oneapi.setUpsamplingMethod(
      pcl::oneapi::MovingLeastSquares<pcl::PointXYZ,
                                      pcl::PointNormal>::RANDOM_UNIFORM_DENSITY);

  for (int i = 0; i < radius.size(); i++) {
    mls.setSearchRadius(radius.at(i));
    mls_oneapi.setSearchRadius(radius.at(i));

    for (int s = 0; s < point_density.size(); s++) {
      mls.setPointDensity(point_density.at(s));
      mls_oneapi.setPointDensity(point_density.at(s));

      mls.process(mls_points);
      mls_oneapi.process(mls_points_oneapi);

      /* Can't compare result as no API to set the random seed #
       * compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-02);
       */
    }
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_voxel_grid_dilation)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::vector<float> dilation_voxel_size =
      config_node["dilation_voxel_size"].as<std::vector<float>>();
  std::vector<int> dilation_iteration =
      config_node["dilation_iteration"].as<std::vector<int>>();

  /* pcl mls have bug to reuse mls object for this test.  Create a new object */
  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mlsThisTest;
  mlsThisTest.setComputeNormals(true);
  mlsThisTest.setInputCloud(cloud_ptr);
  mlsThisTest.setSearchMethod(tree);
  mlsThisTest.setProjectionMethod(pcl::MLSResult::NONE);
  mlsThisTest.setUpsamplingMethod(
      pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::VOXEL_GRID_DILATION);

  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::NONE);
  mls_oneapi.setUpsamplingMethod(
      pcl::oneapi::MovingLeastSquares<pcl::PointXYZ,
                                      pcl::PointNormal>::VOXEL_GRID_DILATION);

  for (int i = 0; i < radius.size(); i++) {
    mlsThisTest.setSearchRadius(radius.at(i));
    mls_oneapi.setSearchRadius(radius.at(i));

    for (int s = 0; s < dilation_voxel_size.size(); s++) {
      mlsThisTest.setDilationVoxelSize(dilation_voxel_size.at(s));
      mls_oneapi.setDilationVoxelSize(dilation_voxel_size.at(s));

      mlsThisTest.setDilationIterations(dilation_iteration.at(0));
      mls_oneapi.setDilationIterations(dilation_iteration.at(0));

      mlsThisTest.process(mls_points);
      mls_oneapi.process(mls_points_oneapi);

      compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-01);
    }
  }
}

TEST(PCL_ONEAPI_MLS, test_projection_distinct_cloud)
{
  std::vector<float> radius = config_node["radius"].as<std::vector<float>>();
  std::string distinct_cloud_file =
      config_node["distinct_cloud_file"].as<std::string>();

  pcl::PointCloud<pcl::PointXYZ>::Ptr distinct_cloud_ptr(
      new pcl::PointCloud<pcl::PointXYZ>());

  std::string absolute_cloud_file = getAbsolutePath(distinct_cloud_file);

  if (loadCloud(absolute_cloud_file.c_str(), *distinct_cloud_ptr) == -1) {
    FAIL();
  }

  /* pcl mls have bug to reuse mls object for this test.  Create a new object */
  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mlsThisTest;
  mlsThisTest.setComputeNormals(true);
  mlsThisTest.setInputCloud(cloud_ptr);
  mlsThisTest.setSearchMethod(tree);
  mlsThisTest.setProjectionMethod(pcl::MLSResult::NONE);
  mlsThisTest.setUpsamplingMethod(
      pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::DISTINCT_CLOUD);

  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::NONE);
  mls_oneapi.setUpsamplingMethod(
      pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal>::DISTINCT_CLOUD);

  for (int i = 0; i < radius.size(); i++) {
    mlsThisTest.setSearchRadius(radius.at(i));
    mls_oneapi.setSearchRadius(radius.at(i));

    mlsThisTest.setDistinctCloud(distinct_cloud_ptr);
    mls_oneapi.setDistinctCloud(distinct_cloud_ptr);

    mlsThisTest.process(mls_points);
    mls_oneapi.process(mls_points_oneapi);

    compare_result(mls_points, mls_points_oneapi, radius.at(i), 1e-01);
  }
}

/* ---[ */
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

  std::string test_file = config_node["test_file"].as<std::string>();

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

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
