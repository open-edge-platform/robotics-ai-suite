/*
 * Copyright (c) 2022 Intel Corporation. All Rights Reserved
 * Software License Agreement (BSD License)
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
 * $Id: test_surface.cpp 6579 2012-07-27 18:57:32Z rusu $
 *
 */

#include <pcl/features/normal_3d.h>
#include <pcl/io/pcd_io.h>
#include <pcl/io/ply_io.h>
#include <pcl/oneapi/surface_omp/gp3.h>
#include <pcl/surface/gp3.h>
#include <pcl/test/gtest.h>
#include <pcl/point_types.h>

#include "../include/pcl/test/common.h"
#include <omp.h>

#include <chrono>

using namespace pcl;
using namespace pcl::io;

PointCloud<PointXYZ>::Ptr cloud(new PointCloud<PointXYZ>);
PointCloud<PointNormal>::Ptr cloud_with_normals(new PointCloud<PointNormal>);
search::KdTree<PointXYZ>::Ptr tree;
search::KdTree<PointNormal>::Ptr tree2;

std::vector<std::string> default_input_file{"using_kinfu_large_scale_output.pcd"};

constexpr int NUM_ITERS = 1;

const int NUM_THREADS = omp_get_max_threads() * 1.4 > 16 ? 18
                                                         : omp_get_max_threads() * 1.4;
const float SPEED_UP_NORMAL = (omp_get_max_threads() >= 16) ? 3.0f : 2.0f;
const float SPEED_UP_ALL = (omp_get_max_threads() >= 16) ? 2.0f : 1.5f;

template <typename Functor>
void
time_run(Functor func, std::string test_desc, bool omp, double& time_taken)
{
  auto start = getTimeStamp();
  for (int iter = 0; iter < NUM_ITERS; iter++) {
    func();
  }
  auto end = getTimeStamp();

  time_taken = (end - start) / (double)NUM_ITERS * 1000.0;

  if (omp)
    std::cout << "OpenMP GP3 time for " << test_desc << " " << time_taken
              << " milliseconds" << "\n";
  else
    std::cout << "Original GP3 time for " << test_desc << " " << time_taken
              << " milliseconds" << "\n";
}

TEST(PCL, GreedyProjectionTriangulation_performance)
{
  // Init objects
  pcl::PolygonMesh triangles, triangles2;
  double openmp_time, serial_time;

  GreedyProjectionTriangulationOMP<PointNormal> gp3_omp;

  // Set parameters
  gp3_omp.setInputCloud(cloud_with_normals);
  gp3_omp.setSearchMethod(tree2);
  gp3_omp.setSearchRadius(0.05);
  gp3_omp.setMu(2.5);
  gp3_omp.setMaximumNearestNeighbors(100);
  gp3_omp.setMaximumSurfaceAngle(M_PI / 4); // 45 degrees
  gp3_omp.setMinimumAngle(M_PI / 18);       // 10 degrees
  gp3_omp.setMaximumAngle(2 * M_PI / 3);    // 120 degrees
  gp3_omp.setNormalConsistency(false);
  gp3_omp.setNumberOfThreads(NUM_THREADS);
  gp3_omp.setBlockOverlapPercentage(0.02);
  gp3_omp.setRemoveDuplicateMesh(true);

  // Reconstruct
  auto gp3_omp_lambda = [&] { gp3_omp.reconstruct(triangles); };

  time_run(gp3_omp_lambda, "GP3", true, openmp_time);

  //  pcl::io::savePLYFile("triangles_output_omp.ply", triangles);

  GreedyProjectionTriangulation<PointNormal> gp3;

  // Set parameters
  gp3.setInputCloud(cloud_with_normals);
  gp3.setSearchMethod(tree2);
  gp3.setSearchRadius(0.05);
  gp3.setMu(2.5);
  gp3.setMaximumNearestNeighbors(100);
  gp3.setMaximumSurfaceAngle(M_PI / 4); // 45 degrees
  gp3.setMinimumAngle(M_PI / 18);       // 10 degrees
  gp3.setMaximumAngle(2 * M_PI / 3);    // 120 degrees
  gp3.setNormalConsistency(false);

  auto gp3_lambda = [&] { gp3.reconstruct(triangles2); };

  time_run(gp3_lambda, "GP3", false, serial_time);

  //  pcl::io::savePLYFile("triangles_output.ply", triangles2);
  EXPECT_GE(serial_time / openmp_time, SPEED_UP_ALL);
}

TEST(PCL, GreedyProjectionTriangulation_performance_without_meshcleanup)
{
  // Init objects
  pcl::PolygonMesh triangles, triangles2;
  double openmp_time, serial_time;

  GreedyProjectionTriangulationOMP<PointNormal> gp3_omp;

  // Set parameters
  gp3_omp.setInputCloud(cloud_with_normals);
  gp3_omp.setSearchMethod(tree2);
  gp3_omp.setSearchRadius(0.05);
  gp3_omp.setMu(2.5);
  gp3_omp.setMaximumNearestNeighbors(100);
  gp3_omp.setMaximumSurfaceAngle(M_PI / 4); // 45 degrees
  gp3_omp.setMinimumAngle(M_PI / 18);       // 10 degrees
  gp3_omp.setMaximumAngle(2 * M_PI / 3);    // 120 degrees
  gp3_omp.setNormalConsistency(false);
  gp3_omp.setNumberOfThreads(NUM_THREADS);
  gp3_omp.setBlockOverlapPercentage(0.02);

  // Reconstruct
  auto gp3_omp_lambda = [&] { gp3_omp.reconstruct(triangles); };

  time_run(gp3_omp_lambda, "GP3", true, openmp_time);

  //  pcl::io::savePLYFile("triangles_output_omp.ply", triangles);

  GreedyProjectionTriangulation<PointNormal> gp3;

  // Set parameters
  gp3.setInputCloud(cloud_with_normals);
  gp3.setSearchMethod(tree2);
  gp3.setSearchRadius(0.05);
  gp3.setMu(2.5);
  gp3.setMaximumNearestNeighbors(100);
  gp3.setMaximumSurfaceAngle(M_PI / 4); // 45 degrees
  gp3.setMinimumAngle(M_PI / 18);       // 10 degrees
  gp3.setMaximumAngle(2 * M_PI / 3);    // 120 degrees
  gp3.setNormalConsistency(false);

  auto gp3_lambda = [&] { gp3.reconstruct(triangles2); };

  time_run(gp3_lambda, "GP3", false, serial_time);

  //  pcl::io::savePLYFile("triangles_output.ply", triangles2);
  EXPECT_GE(serial_time / openmp_time, SPEED_UP_NORMAL);
}

/* ---[ */
int
main(int argc, char** argv)
{
  std::string pcd_0;

  if (argc == 2) {
    pcd_0 = argv[1];
  }
  else {
    pcd_0 = getAbsolutePath(default_input_file[0]);
  }
  // Load file
  pcl::PCLPointCloud2 cloud_blob;
  loadPCDFile(pcd_0, cloud_blob);

  if (cloud_blob.fields.size() > 3) {
    std::cerr << "Only support point cloud file with PointXYZ type." << std::endl;
    return (-1);
  }

  fromPCLPointCloud2(cloud_blob, *cloud);

  // Create search tree
  tree.reset(new search::KdTree<PointXYZ>(false));
  tree->setInputCloud(cloud);

  // Normal estimation
  NormalEstimation<PointXYZ, Normal> n;
  PointCloud<Normal>::Ptr normals(new PointCloud<Normal>());
  n.setInputCloud(cloud);
  n.setSearchMethod(tree);
  n.setKSearch(20);
  n.compute(*normals);

  // Concatenate XYZ and normal information
  pcl::concatenateFields(*cloud, *normals, *cloud_with_normals);

  // Create search tree
  tree2.reset(new search::KdTree<PointNormal>);
  tree2->setInputCloud(cloud_with_normals);

  // Testing
  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());
}
/* ]--- */
