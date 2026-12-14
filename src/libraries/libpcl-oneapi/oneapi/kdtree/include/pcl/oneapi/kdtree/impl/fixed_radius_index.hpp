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
//

#ifndef PCL_ONEAPI_FIXED_RADIUS_INDEX_HPP_
#define PCL_ONEAPI_FIXED_RADIUS_INDEX_HPP_

#include <pcl/oneapi/kdtree/fixed_radius_index.h>
#include <pcl/oneapi/kdtree/impl/fixed_radius_search.hpp>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/oneapi/utils/segmented_sort.h>

using namespace pcl::oneapi;

/// Builds a spatial hash table for a fixed radius search of 3D points.
///
/// \param points    The tensor of 3D points. This tensor may be splitted into
///        multiple batch items by defining points_row_splits_size accordingly.
///
/// \param radius    The radius that will be used for searching.
///
/// \param points_row_splits    Defines the start and end of the points in
///        each batch item. The size of the tensor is batch_size+1. If there is
///        only 1 batch item then this array is [0, num_points]
///
/// \param hash_table_splits    Tensor defining the start and end the hash table
///        for each batch item. This is [0, number of cells] if there is only
///        1 batch item or [0, hash_table_cell_splits_size-1] which is the same.
///
/// \param hash_table_index    This is an output tensor storing the values of
/// the
///        hash table, which are the indices to the points. The size of the
///        tensor must be equal to the number of points.
///
/// \param hash_table_cell_splits    This is an output tensor storing the start
///        of each hash table entry. The size of this array defines the size of
///        the hash table.
///        The hash table size is hash_table_cell_splits_size - 1.
///
template <typename PointT>
void
BuildSpatialHashTable(sycl::queue& q,
                      const PointT& cloud_points,
                      double radius,
                      DeviceArray<uint32_t>& hash_table_index,
                      DeviceArray<uint32_t>& hash_table_cell_splits)
{
  int texture_alignment = 512;

  void* temp_ptr = nullptr;
  size_t temp_size = 0;

  pcl::oneapi::impl::BuildSpatialHashTable(q,
                                           temp_ptr,
                                           temp_size,
                                           texture_alignment,
                                           cloud_points->points.size(),
                                           cloud_points->points.ptr(),
                                           radius,
                                           hash_table_cell_splits.ptr(),
                                           hash_table_cell_splits.size(),
                                           hash_table_index.ptr());

  DeviceArray<uint32_t> temp_array(temp_size, &q, 0, true);
  temp_ptr = temp_array.ptr();

  pcl::oneapi::impl::BuildSpatialHashTable(q,
                                           temp_ptr,
                                           temp_size,
                                           texture_alignment,
                                           cloud_points->points.size(),
                                           cloud_points->points.ptr(),
                                           radius,
                                           hash_table_cell_splits.ptr(),
                                           hash_table_cell_splits.size(),
                                           hash_table_index.ptr());
}

// Fixed radius search. This function computes a list of neighbor indices
/// for each query point. The lists are stored linearly and an exclusive prefix
/// sum defines the start and end of list in the array.
/// In addition the function optionally can return the distances for each
/// neighbor in the same format as the indices to the neighbors.
///
/// \tparam T    Floating-point data type for the point positions.
///
/// \param points    Tensor with the 3D point positions. This must be the tensor
///        that was used for building the spatial hash table.
///
/// \param queries    Tensor with the 3D query positions. This may be the same
///                   tensor as \p points.
///
/// \param radius    The search radius.
///
/// \param points_row_splits    Defines the start and end of the points in each
///        batch item. The size of the tensor is batch_size+1. If there is
///        only 1 batch item then this tensor is [0, num_points]
///
/// \param queries_row_splits    Defines the start and end of the queries in
/// each
///        batch item. The size of the tensor is batch_size+1. If there is
///        only 1 batch item then this tensor is [0, num_queries]
///
/// \param hash_table_splits    Tensor defining the start and end the hash table
///        for each batch item. This is [0, number of cells] if there is only
///        1 batch item or [0, hash_table_cell_splits_size-1] which is the same.
///
/// \param hash_table_index    This is an output of the function
///        BuildSpatialHashTableCPU. This is tensor storing the values of the
///        hash table, which are the indices to the points. The size of the
///        tensor must be equal to the number of points.
///
/// \param hash_table_cell_splits    This is an output of the function
///        BuildSpatialHashTableCPU. The row splits array describing the start
///        and end of each cell.
///
/// \param metric    One of L1, L2, Linf. Defines the distance metric for the
///        search.
///
/// \param ignore_query_point    If true then points with the same position as
///        the query point will be ignored.
///
/// \param return_distances    If true then this function will return the
///        distances for each neighbor to its query point in the same format
///        as the indices.
///        Note that for the L2 metric the squared distances will be returned!!
///
/// \param sort                If true then sort the results in ascending order
/// of distance
///
/// \param neighbors_index     The output tensor that saves the resulting
/// neighbor indices
///
/// \param neighbors_row_splits  Tensor defining the start and end the neighbor
/// indices in each batch item. The size of the tensor is num_query_points + 1
///
/// \param neighbors_distance   The output tensor that saves the resulting
/// neighbor distances.
///
template <class T, typename PointT>
void
FixedRadiusSearch(sycl::queue& q,
                  const pcl::oneapi::PointCloudDev<PointT>& cloud_points,
                  const pcl::oneapi::PointCloudDev<PointT>& queries,
                  double radius,
                  const std::vector<int32_t>& queries_row_splits,
                  const DeviceArray<uint32_t>& hash_table_index,
                  const DeviceArray<uint32_t>& hash_table_cell_splits,
                  const impl::Metric metric,
                  const bool ignore_query_point,
                  const bool return_distances,
                  const bool sort,
                  DeviceArray<int32_t>& neighbors_indices_unsorted,
                  DeviceArray<T>& neighbors_distances_unsorted,
                  DeviceArray<int32_t>& neighbors_indices_sorted,
                  DeviceArray<int32_t>& neighbors_row_splits,
                  DeviceArray<T>& neighbors_distances_sorted)
{
  int texture_alignment = 512;
  void* temp_ptr = nullptr;
  size_t temp_size = 0;

  pcl::oneapi::impl::FixedRadiusSearch(q,
                                       temp_ptr,
                                       temp_size,
                                       texture_alignment,
                                       neighbors_row_splits.ptr(),
                                       cloud_points.points.size(),
                                       cloud_points.points.ptr(),
                                       queries.points.size(),
                                       queries.points.ptr(),
                                       T(radius),
                                       queries_row_splits.size(),
                                       queries_row_splits.data(),
                                       hash_table_cell_splits.size(),
                                       hash_table_cell_splits.ptr(),
                                       hash_table_index.ptr(),
                                       metric,
                                       ignore_query_point,
                                       return_distances,
                                       neighbors_indices_unsorted,
                                       neighbors_distances_unsorted);

  DeviceArray<uint32_t> temp_array(temp_size, &q, 0, true);
  temp_ptr = temp_array.ptr();

  pcl::oneapi::impl::FixedRadiusSearch(q,
                                       temp_ptr,
                                       temp_size,
                                       texture_alignment,
                                       neighbors_row_splits.ptr(),
                                       cloud_points.points.size(),
                                       cloud_points.points.ptr(),
                                       queries.points.size(),
                                       queries.points.ptr(),
                                       T(radius),
                                       queries_row_splits.size(),
                                       queries_row_splits.data(),
                                       hash_table_cell_splits.size(),
                                       hash_table_cell_splits.ptr(),
                                       hash_table_index.ptr(),
                                       metric,
                                       ignore_query_point,
                                       return_distances,
                                       neighbors_indices_unsorted,
                                       neighbors_distances_unsorted);

  if (sort) {

    neighbors_indices_sorted.create(neighbors_indices_unsorted.size(), &q);
    neighbors_distances_sorted.create(neighbors_distances_unsorted.size(), &q);

    int32_t num_segments = neighbors_row_splits.size() - 1;

    pcl::oneapi::SegmentedSortPairs(q,
                                    neighbors_distances_unsorted,
                                    neighbors_indices_unsorted,
                                    neighbors_distances_sorted,
                                    neighbors_indices_sorted,
                                    neighbors_row_splits.ptr(),
                                    neighbors_distances_unsorted.size(),
                                    num_segments);
  }
  else {
    neighbors_indices_sorted = neighbors_indices_unsorted;
    neighbors_distances_sorted = neighbors_distances_unsorted;
  }
}

template <typename PointT>
pcl::oneapi::FixedRadiusIndex<PointT>::FixedRadiusIndex(
    const PointCloudConstPtr& dataset_points, const double radius)
{
  // AssertTensorDtypes(dataset_points, {Float32, Float64});
  SetTensorData(dataset_points, radius);
}

template <typename PointT>
pcl::oneapi::FixedRadiusIndex<PointT>::FixedRadiusIndex(
    const PointCloudConstPtr& dataset_points, double radius, sycl::queue& queue)
: q_(&queue)
{
  SetTensorData(dataset_points, radius);
}

template <typename PointT>
pcl::oneapi::FixedRadiusIndex<PointT>::FixedRadiusIndex(
    const PointCloudDevConstPtr& dataset_points, const double radius)
{
  // AssertTensorDtypes(dataset_points, {Float32, Float64});
  SetTensorData(dataset_points, radius);
}

template <typename PointT>
pcl::oneapi::FixedRadiusIndex<PointT>::FixedRadiusIndex(
    const PointCloudDevConstPtr& dataset_points, double radius, sycl::queue& queue)
: q_(&queue)
{
  SetTensorData(dataset_points, radius);
}

template <typename PointT>
void
pcl::oneapi::FixedRadiusIndex<PointT>::SetTensorData(
    const PointCloudConstPtr& dataset_points, const double radius)
{

  const int32_t num_dataset_points = (*dataset_points).size();
  const int32_t hash_table_size = std::min<int32_t>(
      std::max<int32_t>(hash_table_size_factor * num_dataset_points, 1),
      max_hash_table_size);

  radius_ = radius;

  PointCloudDev tmp(dataset_points, &getQueue());
  dataset_points_ = tmp.makeShared();

  hash_table_index_ =
      pcl::oneapi::DeviceArray<uint32_t>(num_dataset_points, &getQueue(), 0, true);
  hash_table_cell_splits_ =
      pcl::oneapi::DeviceArray<uint32_t>(hash_table_size + 1, &getQueue(), 0, true);

  BuildSpatialHashTable(
      getQueue(), dataset_points_, radius, hash_table_index_, hash_table_cell_splits_);
}

template <typename PointT>
void
pcl::oneapi::FixedRadiusIndex<PointT>::SetTensorData(
    const PointCloudDevConstPtr& dataset_points, const double radius)
{

  const int32_t num_dataset_points = dataset_points->size();
  const int32_t hash_table_size = std::min<int32_t>(
      std::max<int32_t>(hash_table_size_factor * num_dataset_points, 1),
      max_hash_table_size);

  radius_ = radius;

  dataset_points_ = dataset_points;

  hash_table_index_ =
      pcl::oneapi::DeviceArray<uint32_t>(num_dataset_points, &getQueue(), 0, true);
  hash_table_cell_splits_ =
      pcl::oneapi::DeviceArray<uint32_t>(hash_table_size + 1, &getQueue(), 0, true);

  BuildSpatialHashTable(
      getQueue(), dataset_points_, radius, hash_table_index_, hash_table_cell_splits_);
}

template <typename PointT>
int
pcl::oneapi::FixedRadiusIndex<PointT>::radiusSearch(
    const PointCloudConstPtr& query_points,
    std::vector<int32_t>& k_indices,
    std::vector<float>& k_sqr_dists,
    std::vector<int32_t>& k_splits,
    const int start,
    const int end,
    bool sort)
{

  const int32_t num_query_points = end - start;
  std::vector<int32_t> query_row_splits{0, num_query_points};

  DeviceArray<int32_t> d_indices;
  DeviceArray<float> d_sqr_dists;
  DeviceArray<int> d_splits;

  PointCloudDev query_points_(query_points, &getQueue());

  d_splits.create(num_query_points + 1, &getQueue());

  FixedRadiusSearch(getQueue(),
                    *dataset_points_,
                    query_points_,
                    radius_,
                    query_row_splits,
                    hash_table_index_,
                    hash_table_cell_splits_,
                    impl::Metric::L2,
                    false,
                    true,
                    sort,
                    indices_unsorted_,
                    distances_unsorted_,
                    d_indices,
                    d_splits,
                    d_sqr_dists);

  k_indices.resize(d_indices.size());
  k_sqr_dists.resize(d_sqr_dists.size());
  k_splits.resize(d_splits.size());

  d_indices.download(k_indices);
  d_sqr_dists.download(k_sqr_dists);
  d_splits.download(k_splits);

  return k_indices.size();
}

template <typename PointT>
int
pcl::oneapi::FixedRadiusIndex<PointT>::radiusSearch(
    const PointCloudDevConstPtr& query_points,
    DeviceArray<int32_t>& k_indices,
    DeviceArray<float>& k_sqr_dist,
    DeviceArray<int32_t>& k_splits,
    const int start,
    const int end,
    bool sort)
{

  const int32_t num_query_points = end - start;
  std::vector<int32_t> query_row_splits{0, num_query_points};

  PointCloudDev query_points_(num_query_points, 1, &getQueue());
  query_points_.points.upload(query_points->points.ptr() + start, num_query_points);

  k_splits.create(num_query_points + 1, &getQueue());

  FixedRadiusSearch(getQueue(),
                    *dataset_points_,
                    query_points_,
                    radius_,
                    query_row_splits,
                    hash_table_index_,
                    hash_table_cell_splits_,
                    impl::Metric::L2,
                    false,
                    true,
                    sort,
                    indices_unsorted_,
                    distances_unsorted_,
                    k_indices,
                    k_splits,
                    k_sqr_dist);

  return k_indices.size();
}

template <typename PointT>
int
pcl::oneapi::FixedRadiusIndex<PointT>::radiusSearch(
    const PointCloudDevConstPtr& query_points,
    const std::vector<int32_t>& query_row_splits,
    DeviceArray<int32_t>& k_indices,
    DeviceArray<float>& k_sqr_dist,
    DeviceArray<int32_t>& k_splits,
    bool sort)
{

  const int64_t num_query_points = query_points->size();
  if (num_query_points != query_row_splits.back()) {
    std::cerr << "query_points and queries_row_splits has wrong size" << std::endl;
    return -1;
  }

  k_splits.create(num_query_points + 1, &getQueue());

  FixedRadiusSearch(getQueue(),
                    *dataset_points_,
                    *query_points,
                    radius_,
                    query_row_splits,
                    hash_table_index_,
                    hash_table_cell_splits_,
                    impl::Metric::L2,
                    false,
                    true,
                    sort,
                    indices_unsorted_,
                    distances_unsorted_,
                    k_indices,
                    k_splits,
                    k_sqr_dist);

  return k_indices.size();
}

#endif // PCL_ONEAPI_FIXED_RADIUS_INDEX_HPP_
