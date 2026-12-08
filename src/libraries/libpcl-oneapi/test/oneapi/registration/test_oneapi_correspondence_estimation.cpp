/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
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

#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/registration/correspondence_estimation.h>
#include <pcl/oneapi/search/kdtree.h>
#include <pcl/registration/correspondence_estimation.h>
#include <pcl/search/kdtree.h>
#include <pcl/test/gtest.h>

#include "../include/pcl/test/common.h"

std::vector<std::string> default_input_file{"test_P.pcd", "test_Q.pcd"};

//////////////////////////////////////////////////////////////////////////////////////
TEST(CorrespondenceEstimation, CorrespondenceEstimationSetSearchMethod)
{
  // Generating 3 random clouds
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud1(new pcl::PointCloud<pcl::PointXYZ>());
  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud2(new pcl::PointCloud<pcl::PointXYZ>());
  for (std::size_t i = 0; i < 50; i++) {
    cloud1->points.emplace_back(float(rand()), float(rand()), float(rand()));
    cloud2->points.emplace_back(float(rand()), float(rand()), float(rand()));
  }
  // Build a KdTree for each
  pcl::oneapi::search::KdTree<pcl::PointXYZ>::Ptr tree1(
      new pcl::oneapi::search::KdTree<pcl::PointXYZ>());
  tree1->setInputCloud(cloud1);
  pcl::oneapi::search::KdTree<pcl::PointXYZ>::Ptr tree2(
      new pcl::oneapi::search::KdTree<pcl::PointXYZ>());
  tree2->setInputCloud(cloud2);
  // Compute correspondences
  pcl::oneapi::registration::CorrespondenceEstimation<pcl::PointXYZ, pcl::PointXYZ> ce;
  ce.setInputSource(cloud1);
  ce.setInputTarget(cloud2);
  pcl::Correspondences corr_orig;
  ce.determineCorrespondences(corr_orig);
  // Now set the kd trees
  ce.setSearchMethodSource(tree1, true);
  ce.setSearchMethodTarget(tree2, true);
  pcl::Correspondences corr_cached;
  ce.determineCorrespondences(corr_cached);
  // Ensure they're the same
  EXPECT_EQ(corr_orig.size(), corr_cached.size());
  for (std::size_t i = 0; i < corr_orig.size(); i++) {
    EXPECT_EQ(corr_orig[i].index_query, corr_cached[i].index_query);
    EXPECT_EQ(corr_orig[i].index_match, corr_cached[i].index_match);
  }
}

using PointXYZ = pcl::PointXYZ;
using CloudXYZ = pcl::PointCloud<PointXYZ>;
using CloudXYZConstPtr = CloudXYZ::ConstPtr;

CloudXYZ cloud_source, cloud_target;

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(CorrespondenceEstimation, CorrespondenceEstimation)
{
  CloudXYZConstPtr source(new CloudXYZ(cloud_source));
  CloudXYZConstPtr target(new CloudXYZ(cloud_target));

  pcl::CorrespondencesPtr oneapi_correspondences(new pcl::Correspondences);
  pcl::oneapi::registration::CorrespondenceEstimation<PointXYZ, PointXYZ>
      oneapi_corr_est;
  oneapi_corr_est.setInputSource(source);
  oneapi_corr_est.setInputTarget(target);
  oneapi_corr_est.determineCorrespondences(*oneapi_correspondences);

  pcl::CorrespondencesPtr correspondences(new pcl::Correspondences);
  pcl::registration::CorrespondenceEstimation<PointXYZ, PointXYZ> corr_est;
  corr_est.setInputSource(source);
  corr_est.setInputTarget(target);
  corr_est.determineCorrespondences(*correspondences);

  // check for correct order and number of matches
  EXPECT_EQ(int(correspondences->size()), oneapi_correspondences->size());
  if (int(correspondences->size()) == oneapi_correspondences->size()) {
    for (int i = 0; i < oneapi_correspondences->size(); ++i) {
      EXPECT_EQ((*oneapi_correspondences)[i].index_query, i);
      // There is no guarantee that the correspondence point found in oneapi method
      // will match with CPU. However, the points found should have similar distances.
      EXPECT_TRUE(std::abs((*oneapi_correspondences)[i].distance -
                           (*correspondences)[i].distance) < 1e-5f);
    }
  }
}

TEST(CorrespondenceEstimation, ReciprocalCorrespondenceEstimationUnsupported)
{
  CloudXYZConstPtr source(new CloudXYZ(cloud_source));
  CloudXYZConstPtr target(new CloudXYZ(cloud_target));

  pcl::CorrespondencesPtr correspondences(new pcl::Correspondences);
  pcl::oneapi::registration::CorrespondenceEstimation<PointXYZ, PointXYZ> corr_est;
  corr_est.setInputSource(source);
  corr_est.setInputTarget(target);
  EXPECT_THROW(corr_est.determineReciprocalCorrespondences(*correspondences),
               std::runtime_error);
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

  // Input
  if (pcl::io::loadPCDFile(pcd_0, cloud_source) < 0) {
    std::cerr << "Failed to read test file. Please download `test_P.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }
  if (pcl::io::loadPCDFile(pcd_1, cloud_target) < 0) {
    std::cerr << "Failed to read test file. Please download `test_Q.pcd` and pass its "
                 "path to the test."
              << std::endl;
    return (-1);
  }

  testing::InitGoogleTest(&argc, argv);
  return (RUN_ALL_TESTS());

  // Tranpose the cloud_model
  /*for (std::size_t i = 0; i < cloud_model.size (); ++i)
  {
  //  cloud_model[i].z += 1;
  }*/
}
/* ]--- */
