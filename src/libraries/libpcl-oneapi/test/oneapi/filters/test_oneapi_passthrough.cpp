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
#include <pcl/filters/passthrough.h>
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/test/gtest.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"

using pcl::PointCloud;
using pcl::PointXYZ;
using namespace pcl::io;
using namespace pcl::oneapi;

PointCloud<PointXYZ>::Ptr cloud_(new PointCloud<PointXYZ>());
pcl::PointCloud<PointXYZ>::Ptr cloud_filtered(new PointCloud<PointXYZ>);
PointCloudDev<PointXYZ>::Ptr cloud_filtered_oneapi(new PointCloudDev<PointXYZ>);

std::vector<std::string> default_input_file{"using_kinfu_large_scale_output.pcd"};

bool
comparePoints(const PointXYZ& p1, const PointXYZ& p2)
{
  if (p1.x != p2.x)
    return p1.x < p2.x;
  if (p1.y != p2.y)
    return p1.y < p2.y;
  return p1.z < p2.z;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_filters, PassThrough)
{
  // Algorithm tests
  pcl::oneapi::PassThrough<PointXYZ> ps;
  ps.setInputCloud(cloud_);
  ps.setFilterFieldName("z");
  ps.setFilterLimits(0.0, 1.0);
  ps.filter(*cloud_filtered_oneapi);

  std::cout << "oneapi, input  point cloud size: " << cloud_->size() << std::endl;
  std::cout << "oneapi, output point cloud size: " << cloud_filtered_oneapi->size()
            << std::endl;

  // PCL CPU
  pcl::PassThrough<PointXYZ> ps_cpu;
  ps_cpu.setInputCloud(cloud_);

  ps_cpu.setFilterFieldName("z");
  ps_cpu.setFilterLimits(0.0, 1.0);
  ps_cpu.filter(*cloud_filtered);

  std::cout << "cpu   , input  point cloud size: " << cloud_->size() << std::endl;
  std::cout << "cpu   , output point cloud size: " << cloud_filtered->size()
            << std::endl;

  // Check results
  EXPECT_EQ(cloud_filtered_oneapi->size(), cloud_filtered->size());

  std::sort(
      cloud_filtered->points.begin(), cloud_filtered->points.end(), comparePoints);

  std::sort(cloud_filtered_oneapi->points.begin(),
            cloud_filtered_oneapi->points.end(),
            comparePoints);

  for (int i = 0; i < cloud_filtered->size(); i++) {
    if (cloud_filtered_oneapi->points[i].x != cloud_filtered->points[i].x ||
        cloud_filtered_oneapi->points[i].y != cloud_filtered->points[i].y ||
        cloud_filtered_oneapi->points[i].z != cloud_filtered->points[i].z) {
      std::cout << "result check failed, mismatch: " << std::endl;
      std::cout << "index " << i << std::endl;
      std::cout << "gpu {" << cloud_filtered_oneapi->points[i].x << ","
                << cloud_filtered_oneapi->points[i].y << ","
                << cloud_filtered_oneapi->points[i].z << "," << std::endl;
      std::cout << "cpu {" << cloud_filtered->points[i].x << ","
                << cloud_filtered->points[i].y << "," << cloud_filtered->points[i].z
                << "," << std::endl;
      EXPECT_TRUE(false);
    }
  }
  std::cout << "PassThrough, results check pass!" << std::endl;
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
  pcl::PCLPointCloud2 cloud_blob;
  if (loadPCDFile(pcd_0, cloud_blob) < 0) {
    std::cerr << "Failed to read test file " << pcd_0 << std::endl;
    return (-1);
  }
  fromPCLPointCloud2(cloud_blob, *cloud_);

  // Run test
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
