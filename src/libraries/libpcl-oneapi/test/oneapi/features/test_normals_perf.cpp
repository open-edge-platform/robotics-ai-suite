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
#include <pcl/features/normal_3d.h>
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

std::vector<std::string> default_input_file{"cturtle.pcd"};

void
printTestInfo(DataSource source)
{
  std::cout << "Cloud size: " << source.cloud->size() << std::endl;
  std::cout << "Radius: " << source.radius << std::endl;
}

TEST(PCL_FeaturesOneAPIPerf, normals_knn)
{
  DataSource source(file_path);

  std::cout << "Cloud size: " << source.cloud->size() << std::endl;
  std::cout << "K: " << source.k << std::endl;

  pcl::NormalEstimation<PointXYZ, Normal> ne;
  ne.setInputCloud(source.cloud);

  ne.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  ne.setKSearch(source.k);

  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  auto start = getTimeStamp();
  ne.compute(*normals);
  auto end = getTimeStamp();
  double cpu_time_taken = (end - start) * 1000.0;
  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << cpu_time_taken << " ms" << std::endl;

  pcl::oneapi::NormalEstimation<PointXYZ, Normal> ne_device;
  ne_device.setInputCloud(source.cloud_device_);
  ;
  ne_device.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  ne_device.setKSearch(source.k);

  // Warmup
  // pcl::oneapi::NormalEstimation::Normals normals_device;
  pcl::oneapi::PointCloudDev<Normal> normals_device;
  ne_device.compute(normals_device);

  int iteration = 3;
  double oneapi_time_taken = 0.0;
  for (unsigned int idx = 0; idx < iteration; idx++) {
    auto start = getTimeStamp();
    ne_device.compute(normals_device);
    auto end = getTimeStamp();
    oneapi_time_taken += (end - start) * 1000.0;
    ;
  }
  oneapi_time_taken /= iteration;

  std::cout << "PCL(OneAPI) average: " << std::setfill(' ') << std::setw(10)
            << oneapi_time_taken << " ms" << std::endl;

  std::cout << "cpu_time_taken/oneapi_time_taken: "
            << cpu_time_taken / oneapi_time_taken << std::endl;
  EXPECT_GE(cpu_time_taken / oneapi_time_taken, 1.5);
}

TEST(PCL_FeaturesOneAPIPerf, normals_radius_1)
{
  DataSource source(file_path);
  printTestInfo(source);

  std::cout << "!surface" << std::endl;

  pcl::NormalEstimation<PointXYZ, Normal> ne;
  ne.setInputCloud(source.cloud);
  ne.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  ne.setRadiusSearch(source.radius);

  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  auto start = getTimeStamp();
  ne.compute(*normals);
  auto end = getTimeStamp();
  double cpu_time_taken = (end - start) * 1000.0;
  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << cpu_time_taken << " ms" << std::endl;

  pcl::oneapi::NormalEstimation<PointXYZ, Normal> ne_device;
  ne_device.setInputCloud(source.cloud_device_);
  ne_device.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  ne_device.setRadiusSearch(source.radius);

  pcl::oneapi::PointCloudDev<Normal> normals_device;
  ne_device.compute(normals_device);

  int iteration = 3;
  double oneapi_time_taken = 0.0;
  for (unsigned int idx = 0; idx < iteration; idx++) {
    auto start = getTimeStamp();
    ne_device.compute(normals_device);
    auto end = getTimeStamp();
    oneapi_time_taken += (end - start) * 1000.0;
    ;
  }
  oneapi_time_taken /= iteration;

  std::cout << "PCL(OneAPI) average: " << std::setfill(' ') << std::setw(10)
            << oneapi_time_taken << " ms" << std::endl;

  std::cout << "cpu_time_taken/oneapi_time_taken: "
            << cpu_time_taken / oneapi_time_taken << std::endl;
  EXPECT_GE(cpu_time_taken / oneapi_time_taken, 5);
}

TEST(PCL_FeaturesOneAPIPerf, normals_radius_2)
{
  DataSource source(file_path);
  printTestInfo(source);

  std::cout << "surface" << std::endl;

  source.generateSurface();

  pcl::NormalEstimation<PointXYZ, Normal> ne;
  ne.setInputCloud(source.cloud);
  ne.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  ne.setRadiusSearch(source.radius);
  ne.setSearchSurface(source.surface);

  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  auto start = getTimeStamp();
  ne.compute(*normals);
  auto end = getTimeStamp();
  double cpu_time_taken = (end - start) * 1000.0;
  std::cout << "PCL(CPU) average: " << std::setfill(' ') << std::setw(10)
            << cpu_time_taken << " ms" << std::endl;

  pcl::oneapi::NormalEstimation<PointXYZ, Normal> ne_device;
  ne_device.setInputCloud(source.cloud_device_);
  ne_device.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  ne_device.setRadiusSearch(source.radius);
  ne_device.setSearchSurface(source.surface);

  pcl::oneapi::PointCloudDev<Normal> normals_device;
  ne_device.compute(normals_device);

  int iteration = 3;
  double oneapi_time_taken = 0.0;
  for (unsigned int idx = 0; idx < iteration; idx++) {
    auto start = getTimeStamp();
    ne_device.compute(normals_device);
    auto end = getTimeStamp();
    oneapi_time_taken += (end - start) * 1000.0;
    ;
  }
  oneapi_time_taken /= iteration;

  std::cout << "PCL(OneAPI) average: " << std::setfill(' ') << std::setw(10)
            << oneapi_time_taken << " ms" << std::endl;

  std::cout << "cpu_time_taken/oneapi_time_taken: "
            << cpu_time_taken / oneapi_time_taken << std::endl;

  EXPECT_GE(cpu_time_taken / oneapi_time_taken, 4);
}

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
    pcd_0 = argv[1];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
  }

  file_path = pcd_0;

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
