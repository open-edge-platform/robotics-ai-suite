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

#include <algorithm>
#include <fstream>
#include <iostream>

#if defined _MSC_VER
#pragma warning(disable : 4521)
#endif

#if defined _MSC_VER
#pragma warning(default : 4521)
#endif

#include <pcl/io/pcd_io.h>
#include <pcl/io/ply_io.h>
#include <pcl/oneapi/surface/convex_hull.h>
#include <pcl/surface/convex_hull.h>
#include <pcl/point_cloud.h>
#include <pcl/PolygonMesh.h>
// Built without -march=native flag in CMAKE_CXX_FLAGS.
#ifdef BUILD_WITHOUT_NATIVE
#include "convex_hull_golden.h"
#else
#include "convex_hull_golden_native.h"
#endif
using namespace pcl::oneapi;

pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_ptr(new pcl::PointCloud<pcl::PointXYZ>());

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
    pcl::io::savePCDFile(name + ".pcd", cloud, true);
  return result;
};

TEST(PCL_OneAPI_ConvexHull, OneAPI_pseudoConvexHull_function)
{
  PseudoConvexHull3D pch(1e5);

  pcl::PointCloud<pcl::PointXYZ>::Ptr convex_ptr;

  PseudoConvexHull3D::Cloud cloud_device;
  PseudoConvexHull3D::Cloud convex_device;
  cloud_device.upload(cloud_ptr->points);

  pcl::PolygonMesh mesh;

  pch.reconstruct(cloud_device, convex_device);

  convex_ptr.reset(new pcl::PointCloud<pcl::PointXYZ>((int)convex_device.size(), 1));
  convex_device.download(convex_ptr->points);

  pcl::ConvexHull<pcl::PointXYZ> ch;
  ch.setInputCloud(convex_ptr);
  ch.reconstruct(mesh);

  ASSERT_EQ(convex_ptr->width, convex_hull_vertices_sz_bun0);

  int cmp_result = memcmp(&(convex_ptr->points[0]),
                          convex_hull_vertices_bun0,
                          convex_ptr->width * sizeof(pcl::PointXYZ));
  ASSERT_EQ(cmp_result, 0);
}

TEST(PCL_OneAPI_ConvexHull, UsesCallerOwnedQueue)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  PseudoConvexHull3D hull(1e5);
  hull.setQueue(caller_queue);

  PseudoConvexHull3D::Cloud cloud_device(cloud_ptr->size(), &caller_queue);
  PseudoConvexHull3D::Cloud convex_device;
  cloud_device.upload(cloud_ptr->points);
  hull.reconstruct(cloud_device, convex_device);

  EXPECT_EQ(&hull.getQueue(), &caller_queue);
  EXPECT_EQ(&convex_device.getQueue(), &caller_queue);
}

/* ---[ */
int
main(int argc, char** argv)
{
  if (argc < 2) {
    std::cerr << "Need to specify the bun0.pcd file." << std::endl;
    return (-1);
  }
  // Input
  if (loadCloud(argv[1], *cloud_ptr) < 0) {
    std::cerr << "Failed to read test file." << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
