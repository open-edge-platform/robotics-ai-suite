// ----------------------------------------------------------------------------
// -                        Open3D: www.open3d.org                            -
// ----------------------------------------------------------------------------
// The MIT License (MIT)
//
// Copyright (c) 2018-2021 www.open3d.org
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.
// ----------------------------------------------------------------------------

#pragma once

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/pcl_base.h>
#include <pcl/point_types.h>

#include <sycl/sycl.hpp>

namespace pcl {
namespace oneapi {

/// \class FixedRadiusIndex
///
/// \brief FixedRadiusIndex for nearest neighbor range search.
template <typename PointT>
class FixedRadiusIndex {
public:
  /// \brief Parameterized Constructor.
  ///
  /// \param dataset_points Provides a set of data points as Tensor for KDTree
  /// construction.
  using PointCloud = pcl::PointCloud<PointT>;
  using PointCloudConstPtr = typename PointCloud::ConstPtr;
  using PointCloudDev = pcl::oneapi::PointCloudDev<PointT>;
  using PointCloudDevConstPtr = typename PointCloudDev::ConstPtr;

  /// \brief Default Constructor.
  FixedRadiusIndex() : q_(nullptr) {};

  FixedRadiusIndex(const PointCloudConstPtr& dataset_points, const double radius);
  FixedRadiusIndex(const PointCloudDevConstPtr& dataset_points, const double radius);
  FixedRadiusIndex(const PointCloudConstPtr& dataset_points,
                   double radius,
                   sycl::queue& queue);
  FixedRadiusIndex(const PointCloudDevConstPtr& dataset_points,
                   double radius,
                   sycl::queue& queue);

  inline sycl::queue&
  getQueue() const
  {
    return q_ ? *q_ : getDefaultQueue();
  }

  ~FixedRadiusIndex() {};
  FixedRadiusIndex(const FixedRadiusIndex&) = delete;
  FixedRadiusIndex&
  operator=(const FixedRadiusIndex&) = delete;

  void
  SetTensorData(const PointCloudConstPtr& dataset_points, const double radius);
  void
  SetTensorData(const PointCloudDevConstPtr& dataset_points, const double radius);

  int
  radiusSearch(const PointCloudConstPtr& query_points,
               std::vector<int32_t>& k_indices,
               std::vector<float>& k_sqr_dist,
               std::vector<int32_t>& k_splits,
               const int start,
               const int end,
               bool sort = true);

  int
  radiusSearch(const PointCloudDevConstPtr& query_points,
               DeviceArray<int32_t>& k_indices,
               DeviceArray<float>& k_sqr_dist,
               DeviceArray<int32_t>& k_splits,
               const int start,
               const int end,
               bool sort = true);

  int
  radiusSearch(const PointCloudDevConstPtr& query_points,
               const std::vector<int32_t>& query_row_splits,
               DeviceArray<int32_t>& k_indices,
               DeviceArray<float>& k_sqr_dist,
               DeviceArray<int32_t>& k_splits,
               bool sort = true);

  const double hash_table_size_factor = 1.0 / 32;
  const int32_t max_hash_table_size = 33554432;

protected:
  PointCloudDevConstPtr dataset_points_;
  DeviceArray<uint32_t> hash_table_cell_splits_;
  DeviceArray<uint32_t> hash_table_index_;
  DeviceArray<int32_t> indices_unsorted_;
  DeviceArray<float> distances_unsorted_;
  double radius_;
  sycl::queue* q_;
};

} // namespace oneapi
} // namespace pcl

#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/kdtree/impl/fixed_radius_index.hpp>
#endif
