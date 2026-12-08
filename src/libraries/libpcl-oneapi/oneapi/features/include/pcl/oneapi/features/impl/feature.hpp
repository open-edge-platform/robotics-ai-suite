/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2011, Willow Garage, Inc.
 *  Copyright (c) 2012-, Open Perception, Inc.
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
 * $Id$
 *
 */
#ifndef PCL_ONEAPI_FEATURES_IMPL_FEATURES_HPP_
#define PCL_ONEAPI_FEATURES_IMPL_FEATURES_HPP_

#include <pcl/oneapi/containers/initialization.h>
#include <pcl/oneapi/features/feature.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>

using namespace pcl::oneapi;

template <typename PointInT, typename PointOutT>
bool
Feature<PointInT, PointOutT>::initCompute()
{
  if (!PCLBase<PointInT>::initCompute()) {
    PCL_ERROR("[pcl::%s::initCompute] Init failed.\n", getClassName().c_str());
    return (false);
  }

  // If the dataset is empty, just return
  if (input_->points.empty()) {
    PCL_ERROR("[pcl::%s::compute] input_ is empty!\n", getClassName().c_str());
    // Cleanup
    deinitCompute();
    return (false);
  }

  // If no search surface has been defined, use the input dataset as the search surface
  // itself
  if (!surface_) {
    fake_surface_ = true;
    surface_ = input_;
  }

  // Check if a space search locator was given
  if (!tree_) {
    tree_ = std::make_shared<pcl::oneapi::KdTreeFLANN<PointInT>>(false);
  }

  tree_->setQueue(getQueue());

  if (tree_->getInputCloudDev() != surface_) // Make sure the tree searches the surface
  {
    if (k_ != 0) {
      tree_->setInputCloud(surface_);
    }
    else {
      tree_->setInputCloud(surface_, search_radius_);
      tree_->setSortedResults(false);
    }
  }

  // Do a fast check to see if the search parameters are well defined
  if (search_radius_ != 0.0) {
    if (k_ != 0) {
      PCL_ERROR("[pcl::%s::compute] ", getClassName().c_str());
      PCL_ERROR("Both radius (%f) and K (%d) defined! ", search_radius_, k_);
      PCL_ERROR("Set one of them to zero first and then re-run compute ().\n");
      // Cleanup
      deinitCompute();
      return (false);
    }
    else // Use the radiusSearch () function
    {
      search_parameter_ = search_radius_;
      // Declare the search locator definition
      search_method_surface_ = [this](const PointCloudDevInConstPtr& cloud,
                                      double search_radius,
                                      pcl::oneapi::DeviceArray<int>& k_indices,
                                      pcl::oneapi::DeviceArray<float>& k_distances,
                                      pcl::oneapi::DeviceArray<int>& k_splits) {
        return tree_->fixedRadiusSearch(cloud, k_indices, k_distances, k_splits);
      };
    }
  }
  else {
    if (k_ != 0) // Use the nearestKSearch () function
    {
      search_parameter_ = std::min(k_, static_cast<int>(surface_->size()));
      // Declare the search locator definition
      search_method_surface_ = [this](const PointCloudDevInConstPtr& cloud,
                                      int k,
                                      pcl::oneapi::DeviceArray<int>& k_indices,
                                      pcl::oneapi::DeviceArray<float>& k_distances,
                                      pcl::oneapi::DeviceArray<int>& k_splits) {
        return tree_->nearestKSearch(cloud, k, k_indices, k_distances, k_splits);
      };
    }
    else {
      PCL_ERROR("[pcl::%s::compute] Neither radius nor K defined! ",
                getClassName().c_str());
      PCL_ERROR(
          "Set one of them to a positive number first and then re-run compute ().\n");
      // Cleanup
      deinitCompute();
      return (false);
    }
  }
  return (true);
}

template <typename PointInT, typename PointOutT>
bool
Feature<PointInT, PointOutT>::deinitCompute()
{
  // Reset the surface
  if (fake_surface_) {
    surface_.reset();
    fake_surface_ = false;
  }
  return (true);
}

template <typename PointInT, typename PointOutT>
template <typename PointCloudT>
void
Feature<PointInT, PointOutT>::compute(PointCloudT& output)
{
  if (!initCompute()) {
    output.width = output.height = 0;
    output.clear();
    return;
  }

  // Copy the header
  output.header = input_->header;

  // Resize the output dataset
  if (output.size() != indices_->size())
    output.resize(indices_->size());

  // Check if the output will be computed for all points or only a subset
  // If the input width or height are not set, set output width as size
  if (indices_->size() != input_->points.size() ||
      input_->width * input_->height == 0) {
    output.width = indices_->size();
    output.height = 1;
  }
  else {
    output.width = input_->width;
    output.height = input_->height;
  }
  output.is_dense = input_->is_dense;

  // Perform the actual feature computation
  computeFeature(output);

  deinitCompute();
}

#endif // PCL_ONEAPI_FEATURES_IMPL_FEATURES_HPP_
