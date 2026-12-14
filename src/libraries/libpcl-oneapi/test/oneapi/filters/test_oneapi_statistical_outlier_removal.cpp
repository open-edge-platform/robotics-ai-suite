/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
 *  Copyright (c) 2014-, Open Perception, Inc.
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
 */
#include <pcl/filters/statistical_outlier_removal.h>
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/statistical_outlier_removal.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

using pcl::PointXYZ;
using namespace pcl::io;
using namespace pcl::oneapi;

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud(new pcl::PointCloud<PointXYZ>());
pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_filtered(new pcl::PointCloud<PointXYZ>);
pcl::oneapi::PointCloudDev<pcl::PointXYZ>::Ptr
    oneapi_cloud_filtered(new pcl::oneapi::PointCloudDev<PointXYZ>);

std::vector<std::string> default_input_file{"cloud.pcd"};
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_filters, Statistical_Outlier_Removal)
{
  // PCL ONEAPI
  pcl::oneapi::StatisticalOutlierRemoval<pcl::PointXYZ> oneapi_sor;

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> cloud_dev(cloud);
  oneapi_sor.setInputCloud(cloud);
  oneapi_sor.setMeanK(50);
  oneapi_sor.setStddevMulThresh(1.0);
  oneapi_sor.filter(*oneapi_cloud_filtered);

  std::cout << "oneapi, input  point cloud size: " << cloud->size() << std::endl;
  std::cout << "oneapi, output point cloud size: " << oneapi_cloud_filtered->size()
            << std::endl;

  // PCL CPU
  pcl::StatisticalOutlierRemoval<pcl::PointXYZ> sor;
  sor.setInputCloud(cloud);
  sor.setMeanK(50);
  sor.setStddevMulThresh(1.0);
  sor.filter(*cloud_filtered);

  std::cout << "cpu   , input  point cloud size: " << cloud->size() << std::endl;
  std::cout << "cpu   , output point cloud size: " << cloud_filtered->size()
            << std::endl;

  // Check results
  EXPECT_EQ(oneapi_cloud_filtered->size(), cloud_filtered->size());

  for (int i = 0; i < cloud_filtered->size(); i++) {
    if (oneapi_cloud_filtered->points[i].x != cloud_filtered->points[i].x ||
        oneapi_cloud_filtered->points[i].y != cloud_filtered->points[i].y ||
        oneapi_cloud_filtered->points[i].z != cloud_filtered->points[i].z) {
      std::cout << "result check failed, mismatch: " << std::endl;
      std::cout << "index " << i << std::endl;
      std::cout << "gpu {" << oneapi_cloud_filtered->points[i].x << ","
                << oneapi_cloud_filtered->points[i].y << ","
                << oneapi_cloud_filtered->points[i].z << "," << std::endl;
      std::cout << "cpu {" << cloud_filtered->points[i].x << ","
                << cloud_filtered->points[i].y << "," << cloud_filtered->points[i].z
                << "," << std::endl;
      EXPECT_TRUE(false);
    }
  }
  std::cout << "Statistical Outlier Removal function check pass!" << std::endl;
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

  // Load a standard PCD file from disk
  pcl::PCDReader reader;
  if (reader.read<pcl::PointXYZ>(pcd_0, *cloud) < 0) {
    std::cerr << "Failed to read test file" << pcd_0 << std::endl;
    return (-1);
  }

  // Run test
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
