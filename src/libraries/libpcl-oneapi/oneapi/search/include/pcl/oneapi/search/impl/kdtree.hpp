/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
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
 */

#ifndef PCL_ONEAPI_SEARCH_KDTREE_IMPL_HPP_
#define PCL_ONEAPI_SEARCH_KDTREE_IMPL_HPP_

#include <pcl/oneapi/search/kdtree.h>

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree>
pcl::oneapi::search::KdTree<PointT,Tree>::KdTree (bool sorted)
  : pcl::search::Search<PointT> ("KdTree", sorted)
  , tree_ (new Tree (sorted))
{
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> void
pcl::oneapi::search::KdTree<PointT,Tree>::setPointRepresentation (
    const PointRepresentationConstPtr &point_representation)
{
  tree_->setPointRepresentation (point_representation);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> void
pcl::oneapi::search::KdTree<PointT,Tree>::setSortedResults (bool sorted_results)
{
  sorted_results_ = sorted_results;
  tree_->setSortedResults (sorted_results);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> void
pcl::oneapi::search::KdTree<PointT,Tree>::setEpsilon (float eps)
{
  tree_->setEpsilon (eps);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> bool
pcl::oneapi::search::KdTree<PointT,Tree>::setInputCloud (
    const PointCloudConstPtr& cloud, 
    const IndicesConstPtr& indices)
{
  tree_->setInputCloud (cloud, indices);
  input_ = cloud;
  indices_ = indices;
  return true;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> bool
pcl::oneapi::search::KdTree<PointT,Tree>::setInputCloud (const PointCloudConstPtr& cloud,
    const double radius, const IndicesConstPtr &indices) {
  if (tree_) {
    tree_->setInputCloud(cloud, radius);
    return true;
  }
  return false;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT,Tree>::nearestKSearch (
    const PointT &point, int k, Indices &k_indices,
    std::vector<float> &k_sqr_distances) const
{
  return (tree_->nearestKSearch (point, k, k_indices, k_sqr_distances));
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::nearestKSearch(
    const PointCloudConstPtr &cloud, int k, std::vector<std::vector<int>>& indices,
    std::vector<std::vector<float>>& distances)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->nearestKSearch(cloud, k, indices, distances);
  }

  return ret;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::nearestKSearch(
    const PointCloudConstPtr &cloud, int k, std::vector<int>& indices,
    std::vector<float>& distances)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->nearestKSearch(cloud, k, indices, distances);
  }

  return ret;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::nearestKSearch(
    const PointCloudConstPtr &cloud, int k, pcl::oneapi::DeviceArray2D<int>& indices,
    pcl::oneapi::DeviceArray2D<float>& distances)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->nearestKSearch(cloud, k, indices, distances);
  }

  return ret;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::nearestKSearch(
    const PointCloudConstPtr &cloud, int k, pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& distances, pcl::oneapi::DeviceArray<int>& splits)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->nearestKSearch(cloud, k, indices, distances, splits);
  }

  return ret;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT,Tree>::radiusSearch (
    const PointT& point, double radius,
    Indices &k_indices, std::vector<float> &k_sqr_distances,
    unsigned int max_nn) const
{
  return (tree_->radiusSearch (point, radius, k_indices, k_sqr_distances, max_nn));
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::radiusSearch (
    const PointCloudConstPtr &cloud,
    double radius,
    std::vector<std::vector<int>> &k_indices,
    std::vector<std::vector<float>> &k_sqr_dists,
    unsigned int max_nn)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->radiusSearch(cloud, radius, k_indices, k_sqr_dists, max_nn);
  }

  return ret;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, class Tree> int
pcl::oneapi::search::KdTree<PointT, Tree>::radiusSearch (
    const PointCloudConstPtr &cloud,
    double radius,
    std::vector<int> &k_indices,
    std::vector<float> &k_sqr_dists,
    std::vector<int> &k_splits,
    unsigned int start,
    unsigned int end,
    unsigned int max_nn)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->radiusSearch(cloud, radius, k_indices, k_sqr_dists, k_splits, start, end,  max_nn);
  }

  return ret;
}

template <typename PointT, class Tree>
int pcl::oneapi::search::KdTree<PointT, Tree>::fixedRadiusSearch (
    const PointCloudConstPtr &cloud,
    std::vector<int> &k_indices,
    std::vector<float> &k_sqr_dists,
    std::vector<int> &k_splits)
{
  int ret = -1;
  if (tree_) {
    ret = tree_->fixedRadiusSearch(cloud, k_indices, k_sqr_dists, k_splits);
  }

  return ret;
}

#define PCL_INSTANTIATE_OneAPI_KdTree(T) template class PCL_EXPORTS pcl::oneapi::search::KdTree<T>;

#endif  //#ifndef PCL_ONEAPI_SEARCH_KDTREE_IMPL_HPP_


