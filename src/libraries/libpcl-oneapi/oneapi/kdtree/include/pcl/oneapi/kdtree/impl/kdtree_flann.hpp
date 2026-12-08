/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2009-2011, Willow Garage, Inc.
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
#ifndef PCL_ONEAPI_KDTREE_IMPL_FLANN_H_
#define PCL_ONEAPI_KDTREE_IMPL_FLANN_H_

#include <pcl/console/print.h>
#include <pcl/oneapi/kdtree/fixed_radius_index.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/utils/segmented_sort.h>

#include <tbb/tbb.h>

#include <chrono>
#include <cstddef>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>

namespace pcl {
namespace oneapi {
namespace detail {

template <typename PointT, typename = void>
struct has_leading_xyz_floats : std::false_type {};

template <typename PointT>
struct has_leading_xyz_floats<PointT,
                              std::void_t<decltype(std::declval<PointT>().x),
                                          decltype(std::declval<PointT>().y),
                                          decltype(std::declval<PointT>().z)>>
: std::bool_constant<
      std::is_standard_layout_v<PointT> && std::is_same_v<decltype(PointT::x), float> &&
      std::is_same_v<decltype(PointT::y), float> &&
      std::is_same_v<decltype(PointT::z), float> &&
      (sizeof(PointT) >= 3 * sizeof(float)) && (sizeof(PointT) % sizeof(float) == 0)> {
};

template <typename PointT>
constexpr bool
isDirectXyzLayout()
{
  if constexpr (has_leading_xyz_floats<PointT>::value) {
    return offsetof(PointT, x) == 0 && offsetof(PointT, y) == sizeof(float) &&
           offsetof(PointT, z) == 2 * sizeof(float);
  }
  else {
    return false;
  }
}

} // namespace detail
} // namespace oneapi
} // namespace pcl
using time_point = decltype(std::chrono::steady_clock::now());
static inline time_point
get_time_point()
{
  return std::chrono::steady_clock::now();
}
static inline double
get_duration(const time_point& from, const time_point& to)
{
  return std::chrono::duration_cast<std::chrono::duration<double>>(to - from).count();
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
pcl::oneapi::KdTreeFLANN<PointT, Dist>::KdTreeFLANN(bool sorted)
: pcl::KdTree<PointT>(sorted)
, identity_mapping_(false)
, dim_(0)
, total_nr_points_(0)
, param_k_(::flann::SearchParams(-1, epsilon_))
, param_radius_(::flann::SearchParams(-1, epsilon_, sorted))
, flann_oneapi_index_()
, fixed_radius_index_()
, queue_(nullptr)
{
  sorted_ = sorted;
  if (!std::is_same<std::size_t, pcl::index_t>::value) {
    const auto message = "FLANN is not optimized for current index type. Will incur "
                         "extra allocations and copy\n";
    if (std::is_same<int, pcl::index_t>::value) {
      PCL_DEBUG(message); // since this has been the default behavior till PCL 1.12
    }
    else {
      PCL_WARN(message);
    }
  }
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
pcl::oneapi::KdTreeFLANN<PointT, Dist>::KdTreeFLANN(const KdTreeFLANN<PointT, Dist>& k)
: pcl::KdTree<PointT>(false)
, identity_mapping_(false)
, dim_(0)
, total_nr_points_(0)
, param_k_(::flann::SearchParams(-1, epsilon_))
, param_radius_(::flann::SearchParams(-1, epsilon_, false))
, queue_(nullptr)
{
  *this = k;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setEpsilon(float eps)
{
  epsilon_ = eps;
  param_k_ = ::flann::SearchParams(-1, epsilon_);
  param_radius_ = ::flann::SearchParams(-1, epsilon_, sorted_);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setSortedResults(bool sorted)
{
  sorted_ = sorted;
  param_k_ = ::flann::SearchParams(-1, epsilon_);
  param_radius_ = ::flann::SearchParams(-1, epsilon_, sorted_);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
template <typename PointCloudType, typename IndicesType>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloudImpl(const PointCloudType& cloud,
                                                          const IndicesType& indices)
{
  cleanup(); // Perform an automatic cleanup of structures

  epsilon_ = 0.0f; // default error bound value
  dim_ = point_representation_
             ->getNumberOfDimensions(); // Number of dimensions - default is 3 = xyz

  if constexpr (std::is_same<PointCloudType, PointCloudConstPtr>::value)
    input_ = cloud;
  else if constexpr (std::is_same<PointCloudType, PointCloudDevConstPtr>::value)
    input_device_ = cloud;

  indices_ = indices;

  // Allocate enough data
  if (cloud->empty()) {
    PCL_ERROR("[pcl::KdTreeFLANN::setInputCloud] Invalid input!\n");
    return;
  }

  if constexpr (std::is_same_v<PointCloudType, PointCloudDevConstPtr>) {
    const bool default_xyz_rep = (dim_ == 3) && point_representation_ &&
                                 (typeid(*point_representation_) ==
                                  typeid(pcl::DefaultPointRepresentation<PointT>));
    if (indices == nullptr && detail::isDirectXyzLayout<PointT>() && default_xyz_rep) {
      sycl::queue& queue = getQueue();
      const auto ptr_type =
          sycl::get_pointer_type(cloud->points.ptr(), queue.get_context());
      const bool is_device_mem = (ptr_type == sycl::usm::alloc::device);
      const bool is_device_accessible =
          is_device_mem || (ptr_type == sycl::usm::alloc::shared);

      if (is_device_mem || (is_device_accessible && cloud->is_dense)) {
        const uindex_t n = static_cast<uindex_t>(cloud->size());
        const int leaf_size = std::min(64, static_cast<int>(n));
        ::flann::KDTreeOneAPI3dIndexParams index_params(leaf_size);
        // Note: PCL XYZ point types store data[3] = 1.0f (homogeneous w), whereas
        // FLANN's float4 distance kernel expects w = 0.0f, so we keep
        // input_is_gpu_float4 = false and let FLANN unpack x,y,z,0 on-device.

        ::flann::Matrix<float> device_matrix(
            const_cast<float*>(reinterpret_cast<const float*>(cloud->points.ptr())),
            n,
            3,
            sizeof(PointT));

        auto candidate =
            std::make_shared<OneAPIIndex>(device_matrix, queue, index_params);
        try {
          candidate->buildIndex();
          flann_oneapi_index_ = std::move(candidate);
          cloud_.reset();
          index_mapping_.clear();
          identity_mapping_ = true;
          total_nr_points_ = n;
          return;
        } catch (const ::flann::FLANNException&) {
          if (is_device_mem) {
            throw;
          }
          // Shared-USM cloud may contain non-finite points despite is_dense == true;
          // fall back to host NaN-filtering path.
        }
      }
    }
  }

  if (indices != nullptr) {
    convertCloudToArray(cloud, *indices_);
  }
  else {
    convertCloudToArray(*cloud);
  }
  total_nr_points_ = static_cast<uindex_t>(index_mapping_.size());
  if (total_nr_points_ == 0) {
    PCL_ERROR("[pcl::KdTreeFLANN::setInputCloud] Cannot create a KDTree with an empty "
              "input cloud!\n");
    return;
  }

  const int leaf_size = std::min(64, static_cast<int>(total_nr_points_));

  flann_oneapi_index_.reset(
      new OneAPIIndex(::flann::Matrix<float>(cloud_.get(), index_mapping_.size(), dim_),
                      getQueue(),
                      ::flann::KDTreeOneAPI3dIndexParams(leaf_size)));

  flann_oneapi_index_->buildIndex();
}

template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloud(const PointCloudConstPtr& cloud,
                                                      const IndicesConstPtr& indices)
{
  setInputCloudImpl(cloud, indices);
}

template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloud(
    const PointCloudDevConstPtr& cloud, const IndicesConstPtr& indices)
{
  setInputCloudImpl(cloud, indices);
}

template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloud(const float* d_points,
                                                      std::size_t num_points,
                                                      std::size_t point_stride_bytes)
{
  cleanup();
  epsilon_ = 0.0f;
  dim_ = 3;
  input_.reset();
  input_device_.reset();

  if (!d_points || num_points == 0) {
    flann_oneapi_index_.reset();
    cloud_.reset();
    total_nr_points_ = 0;
    identity_mapping_ = true;
    PCL_ERROR("[pcl::KdTreeFLANN::setInputCloud] Invalid input!\n");
    return;
  }

  const std::size_t stride_bytes =
      (point_stride_bytes == 0) ? (3 * sizeof(float)) : point_stride_bytes;
  if (stride_bytes < 3 * sizeof(float) || (stride_bytes % sizeof(float)) != 0) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::setInputCloud: point_stride_bytes must be 0 or a "
        "multiple of sizeof(float) >= 3 * sizeof(float)");
  }

  const uindex_t n = static_cast<uindex_t>(num_points);
  const int leaf_size = std::min(64, static_cast<int>(n));
  ::flann::KDTreeOneAPI3dIndexParams index_params(leaf_size);
  ::flann::Matrix<float> device_matrix(
      const_cast<float*>(d_points), n, 3, stride_bytes);

  auto candidate =
      std::make_shared<OneAPIIndex>(device_matrix, getQueue(), index_params);
  candidate->buildIndex();
  flann_oneapi_index_ = std::move(candidate);
  cloud_.reset();
  index_mapping_.clear();
  identity_mapping_ = true;
  total_nr_points_ = n;
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
template <typename PointCloudType>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloudImpl(const PointCloudType& cloud,
                                                          const double radius)
{
  cleanup(); // Perform an automatic cleanup of structures

  /* Fixed radius search haven't support Indices */
  /* Search full cloud */

  if constexpr (std::is_same<PointCloudType, PointCloudConstPtr>::value)
    input_ = cloud;
  else if constexpr (std::is_same<PointCloudType, PointCloudDevConstPtr>::value)
    input_device_ = cloud;

  if (cloud->empty()) {
    PCL_ERROR("[pcl::KdTreeFLANN::setInputCloud] Invalid input!\n");
    return;
  }

  fixed_radius_index_ = std::make_shared<pcl::oneapi::FixedRadiusIndex<PointT>>(
      cloud, radius, getQueue());
}

template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloud(const PointCloudConstPtr& cloud,
                                                      const double radius)
{
  setInputCloudImpl(cloud, radius);
}

template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::setInputCloud(
    const PointCloudDevConstPtr& cloud, const double radius)
{
  setInputCloudImpl(cloud, radius);
}

///////////////////////////////////////////////////////////////////////////////////////////
namespace pcl {
namespace oneapi {
namespace detail {
// Replace using constexpr in C++17
template <class IndexT,
          class A,
          class B,
          class C,
          class D,
          class F,
          CompatWithFlann<IndexT> = true>
int
knn_search(A& index, B& query, C& k_indices, D& dists, unsigned int k, F& params)
{
  // Wrap k_indices vector (no data allocation)
  ::flann::Matrix<index_t> k_indices_mat(&k_indices[0], 1, k);
  return index.knnSearch(query, k_indices_mat, dists, k, params);
}

template <class IndexT,
          class A,
          class B,
          class C,
          class D,
          class F,
          NotCompatWithFlann<IndexT> = true>
int
knn_search(A& index, B& query, C& k_indices, D& dists, unsigned int k, F& params)
{
  std::vector<std::size_t> indices(k);
  k_indices.resize(k);
  // Wrap indices vector (no data allocation)
  ::flann::Matrix<std::size_t> indices_mat(&indices[0], 1, k);
  auto ret = index.knnSearch(query, indices_mat, dists, k, params);
  std::copy(indices.cbegin(), indices.cend(), k_indices.begin());
  return ret;
}

template <class IndexT, class A, class B, class F, CompatWithFlann<IndexT> = true>
int
knn_search(A& index,
           B& query,
           std::vector<Indices>& k_indices,
           std::vector<std::vector<float>>& dists,
           unsigned int k,
           F& params)
{
  return index.knnSearch(query, k_indices, dists, k, params);
}

template <class IndexT, class A, class B, class F, NotCompatWithFlann<IndexT> = true>
int
knn_search(A& index,
           B& query,
           std::vector<Indices>& k_indices,
           std::vector<std::vector<float>>& dists,
           unsigned int k,
           F& params)
{
  std::vector<std::vector<std::size_t>> indices;
  // flann will resize accordingly
  auto ret = index.knnSearch(query, indices, dists, k, params);

  k_indices.resize(indices.size());
  {
    auto it = indices.cbegin();
    auto jt = k_indices.begin();
    for (; it != indices.cend(); ++it, ++jt) {
      jt->resize(it->size());
      std::copy(it->cbegin(), it->cend(), jt->begin());
    }
  }
  return ret;
}
} // namespace detail
template <class FlannIndex,
          class Query,
          class Indices,
          class Distances,
          class SearchParams>
int
knn_search(const FlannIndex& index,
           const Query& query,
           Indices& indices,
           Distances& dists,
           unsigned int k,
           const SearchParams& params)
{
  return detail::knn_search<pcl::index_t>(index, query, indices, dists, k, params);
}
} // namespace oneapi
} // namespace pcl

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointT& point,
    unsigned int k,
    Indices& k_indices,
    std::vector<float>& k_distances) const
{
  assert(point_representation_->isValid(point) &&
         "Invalid (NaN, Inf) point coordinates given to nearestKSearch!");

  if (k > total_nr_points_)
    k = total_nr_points_;

  k_indices.resize(k);
  k_distances.resize(k);

  if (k == 0)
    return 0;

  std::vector<float> query(dim_);
  point_representation_->vectorize(static_cast<PointT>(point), query);

  // Wrap the k_distances vector (no data copy)
  ::flann::Matrix<float> k_distances_mat(&k_distances[0], 1, k);

  std::vector<int> flann_indices(k);
  ::flann::Matrix<int> flann_indices_mat(flann_indices.data(), 1, k);
  flann_oneapi_index_->knnSearch(::flann::Matrix<float>(query.data(), 1, dim_),
                                 flann_indices_mat,
                                 k_distances_mat,
                                 k,
                                 param_k_);
  std::copy(flann_indices.cbegin(), flann_indices.cend(), k_indices.begin());

  // Do mapping to original point cloud
  if (!identity_mapping_) {
    for (std::size_t i = 0; i < static_cast<std::size_t>(k); ++i) {
      auto& neighbor_index = k_indices[i];
      neighbor_index = index_mapping_[neighbor_index];
    }
  }

  return (k);
}

///////////////////////////////////////////////////////////////////////////////////////////
namespace pcl {
namespace oneapi {
namespace detail {
// Replace using constexpr in C++17
template <class IndexT,
          class A,
          class B,
          class C,
          class D,
          class F,
          CompatWithFlann<IndexT> = true>
int
radius_search(A& index, B& query, C& k_indices, D& dists, float radius, F& params)
{
  std::vector<pcl::Indices> indices(1);
  int neighbors_in_radius = index.radiusSearch(query, indices, dists, radius, params);
  k_indices = std::move(indices[0]);
  return neighbors_in_radius;
}

template <class IndexT,
          class A,
          class B,
          class C,
          class D,
          class F,
          NotCompatWithFlann<IndexT> = true>
int
radius_search(A& index, B& query, C& k_indices, D& dists, float radius, F& params)
{
  std::vector<std::vector<std::size_t>> indices(1);
  int neighbors_in_radius = index.radiusSearch(query, indices, dists, radius, params);
  k_indices.resize(indices[0].size());
  std::copy(indices[0].cbegin(), indices[0].cend(), k_indices.begin());
  return neighbors_in_radius;
}

template <class IndexT, class A, class B, class F, CompatWithFlann<IndexT> = true>
int
radius_search(A& index,
              B& query,
              std::vector<Indices>& k_indices,
              std::vector<std::vector<float>>& dists,
              float radius,
              F& params)
{
  return index.radiusSearch(query, k_indices, dists, radius, params);
}

template <class IndexT, class A, class B, class F, NotCompatWithFlann<IndexT> = true>
int
radius_search(A& index,
              B& query,
              std::vector<Indices>& k_indices,
              std::vector<std::vector<float>>& dists,
              float radius,
              F& params)
{
  std::vector<std::vector<std::size_t>> indices;
  // flann will resize accordingly
  auto ret = index.radiusSearch(query, indices, dists, radius, params);

  k_indices.resize(indices.size());
  {
    auto it = indices.cbegin();
    auto jt = k_indices.begin();
    for (; it != indices.cend(); ++it, ++jt) {
      jt->resize(it->size());
      std::copy(it->cbegin(), it->cend(), jt->begin());
    }
  }
  return ret;
}
} // namespace detail
template <class FlannIndex,
          class Query,
          class Indices,
          class Distances,
          class SearchParams>
int
radius_search(const FlannIndex& index,
              const Query& query,
              Indices& indices,
              Distances& dists,
              float radius,
              const SearchParams& params)
{
  return detail::radius_search<pcl::index_t>(
      index, query, indices, dists, radius, params);
}
} // namespace oneapi
} // namespace pcl

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearch(const PointT& point,
                                                     double radius,
                                                     Indices& k_indices,
                                                     std::vector<float>& k_sqr_dists,
                                                     unsigned int max_nn) const
{
  assert(point_representation_->isValid(point) &&
         "Invalid (NaN, Inf) point coordinates given to radiusSearch!");

  std::vector<float> query(dim_);
  point_representation_->vectorize(static_cast<PointT>(point), query);

  // Has max_nn been set properly?
  if (max_nn == 0 || max_nn > total_nr_points_)
    max_nn = total_nr_points_;

  std::vector<std::vector<float>> dists(1);

  ::flann::SearchParams params(param_radius_);
  if (max_nn == total_nr_points_)
    params.max_neighbors = -1; // return all neighbors in radius
  else
    params.max_neighbors = max_nn;

  auto query_mat = ::flann::Matrix<float>(query.data(), 1, dim_);
  std::vector<std::vector<int>> flann_indices(1);
  int neighbors_in_radius = flann_oneapi_index_->radiusSearch(
      query_mat, flann_indices, dists, static_cast<float>(radius * radius), params);
  k_indices.assign(flann_indices[0].cbegin(), flann_indices[0].cend());

  k_sqr_dists = dists[0];

  // Do mapping to original point cloud
  if (!identity_mapping_) {
    for (int i = 0; i < neighbors_in_radius; ++i) {
      auto& neighbor_index = k_indices[i];
      neighbor_index = index_mapping_[neighbor_index];
    }
  }

  return (neighbors_in_radius);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::cleanup()
{
  // Data array cleanup
  index_mapping_.clear();

  if (indices_)
    indices_.reset();
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
template <typename CloudT>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::convertCloudToArray(const CloudT& cloud)
{
  // No point in doing anything if the array is empty
  if (cloud.empty()) {
    cloud_.reset();
    return;
  }

  const auto original_no_of_points = cloud.size();

  cloud_.reset(new float[original_no_of_points * dim_], std::default_delete<float[]>());
  float* cloud_ptr = cloud_.get();
  index_mapping_.reserve(original_no_of_points);
  identity_mapping_ = true;

  for (std::size_t cloud_index = 0; cloud_index < original_no_of_points;
       ++cloud_index) {
    // Check if the point is invalid
    if (!point_representation_->isValid(cloud[cloud_index])) {
      identity_mapping_ = false;
      continue;
    }

    index_mapping_.push_back(cloud_index);

    point_representation_->vectorize(cloud[cloud_index], cloud_ptr);
    cloud_ptr += dim_;
  }
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
template <typename CloudT>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::convertCloudToArray(
    const CloudT& cloud, ::flann::Matrix<float>& device_cloud)
{
  const auto original_no_of_points = cloud->size();

  std::vector<int> valid_indices(original_no_of_points);
  int cur_ptr = 0;
  for (std::size_t i = 0; i < original_no_of_points; ++i) {
    if (!point_representation_->isValid((*cloud)[i])) {
      valid_indices[i] = -1;
    }
    else {
      valid_indices[i] = cur_ptr;
      cur_ptr += dim_;
    }
  }

  tbb::parallel_for(
      tbb::blocked_range<size_t>(0, cloud->size()),
      [&](const tbb::blocked_range<size_t>& range) {
        for (int cloud_index = range.begin(); cloud_index < range.end();
             cloud_index++) {
          if (valid_indices[cloud_index] != -1) {
            float* cloud_ptr = device_cloud.ptr() + valid_indices[cloud_index];
            point_representation_->vectorize((*cloud)[cloud_index], cloud_ptr);
          }
        }
      });
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointT, typename Dist>
template <typename CloudT>
void
pcl::oneapi::KdTreeFLANN<PointT, Dist>::convertCloudToArray(const CloudT& cloud,
                                                            const Indices& indices)
{
  // No point in doing anything if the array is empty
  if (cloud->empty()) {
    cloud_.reset();
    return;
  }

  int original_no_of_points = static_cast<int>(indices.size());

  cloud_.reset(new float[original_no_of_points * dim_], std::default_delete<float[]>());
  float* cloud_ptr = cloud_.get();
  index_mapping_.reserve(original_no_of_points);
  // its a subcloud -> false
  // true only identity:
  //     - indices size equals cloud size
  //     - indices only contain values between 0 and cloud.size - 1
  //     - no index is multiple times in the list
  //     => index is complete
  // But we can not guarantee that => identity_mapping_ = false
  identity_mapping_ = false;

  for (const auto& index : indices) {
    // Check if the point is invalid
    if (!point_representation_->isValid((*cloud)[index]))
      continue;

    // map from 0 - N -> indices [0] - indices [N]
    index_mapping_.push_back(
        index); // If the returned index should be for the indices vector

    point_representation_->vectorize((*cloud)[index], cloud_ptr);
    cloud_ptr += dim_;
  }
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchImpl(
    const PointCloudType& cloud,
    int k,
    std::vector<std::vector<int>>& indices,
    std::vector<std::vector<float>>& distances)
{
  sycl::queue& queue = getQueue();
  pcl::oneapi::DeviceArray<float> device_query(cloud->size() * dim_, &queue);
  ::flann::Matrix<float> query_mat(device_query.ptr(), cloud->size(), dim_);
  k = std::min(k, static_cast<int>(total_nr_points_));

  convertCloudToArray(cloud, query_mat);

  int num;
  int buffer_size = cloud->size() * k;
  pcl::oneapi::DeviceArray<int> device_ind(buffer_size, &queue);
  ::flann::Matrix<int> device_indices(device_ind.ptr(), cloud->size(), k);
  pcl::oneapi::DeviceArray<float> device_dist(buffer_size, &queue);
  ::flann::Matrix<float> device_distances(device_dist.ptr(), cloud->size(), k);
  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = flann::FLANN_True;
  num = flann_oneapi_index_->knnSearch(
      query_mat, device_indices, device_distances, k, params);

  indices.resize(cloud->size());
  distances.resize(cloud->size());

  int rows = cloud->size();
  for (size_t i = 0; i < rows; i++) {
    indices[i].resize(k);
    distances[i].resize(k);
    for (size_t j = 0; j < k; j++) {
      indices[i][j] = device_indices[i][j];
      distances[i][j] = device_distances[i][j];
    }
  }

  return num;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudConstPtr& cloud,
    int k,
    std::vector<std::vector<int>>& indices,
    std::vector<std::vector<float>>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudDevConstPtr& cloud,
    int k,
    std::vector<std::vector<int>>& indices,
    std::vector<std::vector<float>>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchImpl(
    const PointCloudType& cloud,
    int k,
    std::vector<int>& indices,
    std::vector<float>& distances)
{
  sycl::queue& queue = getQueue();
  pcl::oneapi::DeviceArray<float> device_query(cloud->size() * dim_, &queue);
  flann::Matrix<float> query_mat(device_query.ptr(), cloud->size(), dim_);

  convertCloudToArray(cloud, query_mat);

  int num;
  int buffer_size = cloud->size() * k;
  pcl::oneapi::DeviceArray<int> device_ind(buffer_size, &queue);
  flann::Matrix<int> device_indices(device_ind.ptr(), cloud->size(), k);
  pcl::oneapi::DeviceArray<float> device_dist(buffer_size, &queue);
  flann::Matrix<float> device_distances(device_dist.ptr(), cloud->size(), k);
  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = flann::FLANN_True;
  num = flann_oneapi_index_->knnSearch(
      query_mat, device_indices, device_distances, k, params);

  indices.insert(indices.end(), device_indices[0], device_indices[0] + buffer_size);
  distances.insert(
      distances.end(), device_distances[0], device_distances[0] + buffer_size);

  return num;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(const PointCloudConstPtr& cloud,
                                                       int k,
                                                       std::vector<int>& indices,
                                                       std::vector<float>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudDevConstPtr& cloud,
    int k,
    std::vector<int>& indices,
    std::vector<float>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchImpl(
    const PointCloudType& cloud,
    int k,
    pcl::oneapi::DeviceArray2D<int>& indices,
    pcl::oneapi::DeviceArray2D<float>& distances)
{
  k = std::min(k, static_cast<int>(total_nr_points_));
  sycl::queue& queue = getQueue();

  pcl::oneapi::DeviceArray<float> device_query(cloud->size() * dim_, &queue);
  flann::Matrix<float> query_mat(device_query.ptr(), cloud->size(), dim_);

  convertCloudToArray(cloud, query_mat);

  int num;

  pcl::oneapi::DeviceArray2D<int> device_ind;
  device_ind.create(cloud->size(), k, &queue);
  pcl::oneapi::DeviceArray2D<float> device_dist;
  device_dist.create(cloud->size(), k, &queue);

  flann::Matrix<float> flann_distances(device_dist.ptr(), cloud->size(), k);
  flann::Matrix<int> flann_indices(device_ind.ptr(), cloud->size(), k);

  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = flann::FLANN_True;
  num = flann_oneapi_index_->knnSearch(
      query_mat, flann_indices, flann_distances, k, params);
  indices = device_ind;
  distances = device_dist;

  return num;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray2D<int>& indices,
    pcl::oneapi::DeviceArray2D<float>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudDevConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray2D<int>& indices,
    pcl::oneapi::DeviceArray2D<float>& distances)
{
  return nearestKSearchImpl(cloud, k, indices, distances);
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchImpl(
    const PointCloudType& cloud,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& distances,
    pcl::oneapi::DeviceArray<int>& splits)
{
  sycl::queue& queue = getQueue();
  pcl::oneapi::DeviceArray<float> device_query(cloud->size() * dim_, &queue);
  flann::Matrix<float> query_mat(device_query.ptr(), cloud->size(), dim_);
  k = std::min(k, static_cast<int>(total_nr_points_));

  convertCloudToArray(cloud, query_mat);

  int num;
  int buffer_size = cloud->size() * k;
  pcl::oneapi::DeviceArray<int> device_ind(buffer_size, &queue);
  pcl::oneapi::DeviceArray<float> device_dist(buffer_size, &queue);
  flann::Matrix<int> flann_indices(device_ind.ptr(), cloud->size(), k);
  flann::Matrix<float> flann_distances(device_dist.ptr(), cloud->size(), k);
  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = flann::FLANN_True;
  num = flann_oneapi_index_->knnSearch(
      query_mat, flann_indices, flann_distances, k, params);

  splits.create(cloud->size() + 1, &queue);
  std::fill(splits.begin(), splits.end(), k);
  std::exclusive_scan(splits.begin(), splits.end(), splits.begin(), 0);

  indices = device_ind;
  distances = device_dist;

  return num;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& distances,
    pcl::oneapi::DeviceArray<int>& splits)
{
  return nearestKSearchImpl(cloud, k, indices, distances, splits);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudDevConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& distances,
    pcl::oneapi::DeviceArray<int>& splits)
{
  return nearestKSearchImpl(cloud, k, indices, distances, splits);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const float* d_queries,
    std::size_t num_queries,
    int k,
    int* d_indices,
    float* d_dists,
    std::size_t query_stride_bytes) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || num_queries == 0 || k <= 0) {
    return 0;
  }
  if (!d_queries || !d_indices || !d_dists) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearch: USM query/output pointers must not "
        "be null");
  }

  const std::size_t stride_bytes =
      (query_stride_bytes == 0) ? (3 * sizeof(float)) : query_stride_bytes;
  if (stride_bytes < 3 * sizeof(float) || (stride_bytes % sizeof(float)) != 0) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearch: query_stride_bytes must be 0 or a "
        "multiple of sizeof(float) >= 3 * sizeof(float)");
  }

  const int clamped_k = std::min(k, static_cast<int>(total_nr_points_));
  ::flann::Matrix<float> query_mat(
      const_cast<float*>(d_queries), num_queries, 3, stride_bytes);
  ::flann::Matrix<int> indices_mat(d_indices, num_queries, clamped_k);
  ::flann::Matrix<float> dists_mat(d_dists, num_queries, clamped_k);

  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = ::flann::FLANN_True;

  const int num = flann_oneapi_index_->knnSearch(
      query_mat, indices_mat, dists_mat, clamped_k, params);

  if (!identity_mapping_ && !index_mapping_.empty()) {
    sycl::queue& queue = getQueue();
    const std::size_t total_results = num_queries * static_cast<std::size_t>(clamped_k);
    pcl::oneapi::DeviceArray<int> mapping_dev;
    mapping_dev.create(index_mapping_.size(), DEVICE_MEMORY, &queue);
    const std::size_t map_size = index_mapping_.size();
    queue.memcpy(mapping_dev.ptr(), index_mapping_.data(), map_size * sizeof(int))
        .wait_and_throw();
    const int* map_ptr = mapping_dev.ptr();
    queue
        .parallel_for(sycl::range<1>(total_results),
                      [=](sycl::id<1> idx) {
                        const int raw = d_indices[idx[0]];
                        if (raw >= 0 && static_cast<std::size_t>(raw) < map_size) {
                          d_indices[idx[0]] = map_ptr[raw];
                        }
                      })
        .wait_and_throw();
  }

  return num;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const float* d_queries,
    std::size_t num_queries,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& dists,
    std::size_t query_stride_bytes) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || num_queries == 0 || k <= 0) {
    return 0;
  }
  if (!d_queries) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearch: d_queries must not be null");
  }

  const int clamped_k = std::min(k, static_cast<int>(total_nr_points_));
  const std::size_t required = num_queries * static_cast<std::size_t>(clamped_k);

  if (indices.size() < required || dists.size() < required) {
    sycl::queue& queue = getQueue();
    const bool use_device_mem =
        (sycl::get_pointer_type(d_queries, queue.get_context()) ==
         sycl::usm::alloc::device);
    if (indices.size() < required) {
      if (use_device_mem) {
        indices.create(required, DEVICE_MEMORY, &queue);
      }
      else {
        indices.create(required, &queue);
      }
    }
    if (dists.size() < required) {
      if (use_device_mem) {
        dists.create(required, DEVICE_MEMORY, &queue);
      }
      else {
        dists.create(required, &queue);
      }
    }
  }

  return nearestKSearch(d_queries,
                        num_queries,
                        clamped_k,
                        indices.ptr(),
                        dists.ptr(),
                        query_stride_bytes);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearch(
    const PointCloudDevConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& dists) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || !cloud || cloud->empty() ||
      k <= 0) {
    return 0;
  }

  const bool default_xyz_rep = (dim_ == 3) && point_representation_ &&
                               (typeid(*point_representation_) ==
                                typeid(pcl::DefaultPointRepresentation<PointT>));
  if (detail::isDirectXyzLayout<PointT>() && default_xyz_rep) {
    sycl::queue& queue = getQueue();
    const auto ptr_type =
        sycl::get_pointer_type(cloud->points.ptr(), queue.get_context());
    if (ptr_type == sycl::usm::alloc::device || ptr_type == sycl::usm::alloc::shared) {
      return nearestKSearch(reinterpret_cast<const float*>(cloud->points.ptr()),
                            cloud->size(),
                            k,
                            indices,
                            dists,
                            sizeof(PointT));
    }
  }

  // Fallback for custom PointRepresentation or non-standard point layout
  sycl::queue& queue = getQueue();
  pcl::oneapi::DeviceArray<float> device_query(cloud->size() * dim_, &queue);
  ::flann::Matrix<float> query_mat(device_query.ptr(), cloud->size(), dim_);
  const_cast<KdTreeFLANN<PointT, Dist>*>(this)->convertCloudToArray(cloud, query_mat);
  return nearestKSearch(
      device_query.ptr(), cloud->size(), k, indices, dists, dim_ * sizeof(float));
}

template <typename PointT, typename Dist>
sycl::event
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchAsync(
    const float* d_queries,
    std::size_t num_queries,
    int k,
    int* d_indices,
    float* d_dists,
    std::size_t query_stride_bytes,
    const std::vector<sycl::event>& deps) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || num_queries == 0 || k <= 0) {
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return getQueue().submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }
  if (!d_queries || !d_indices || !d_dists) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearchAsync: USM query/output pointers must "
        "not be null");
  }

  const std::size_t stride_bytes =
      (query_stride_bytes == 0) ? (3 * sizeof(float)) : query_stride_bytes;
  if (stride_bytes < 3 * sizeof(float) || (stride_bytes % sizeof(float)) != 0) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearchAsync: query_stride_bytes must be 0 "
        "or a multiple of sizeof(float) >= 3 * sizeof(float)");
  }

  const int clamped_k = std::min(k, static_cast<int>(total_nr_points_));
  ::flann::Matrix<float> query_mat(
      const_cast<float*>(d_queries), num_queries, 3, stride_bytes);
  ::flann::Matrix<int> indices_mat(d_indices, num_queries, clamped_k);
  ::flann::Matrix<float> dists_mat(d_dists, num_queries, clamped_k);

  ::flann::SearchParams params(param_k_);
  params.matrices_in_gpu_ram = true;
  params.use_heap = ::flann::FLANN_True;

  sycl::event search_ev = flann_oneapi_index_->knnSearchGpuAsync(
      query_mat, indices_mat, dists_mat, clamped_k, params, deps);

  if (!identity_mapping_ && !index_mapping_.empty()) {
    sycl::queue& queue = getQueue();
    const std::size_t total_results = num_queries * static_cast<std::size_t>(clamped_k);
    pcl::oneapi::DeviceArray<int> mapping_dev;
    mapping_dev.create(index_mapping_.size(), DEVICE_MEMORY, &queue);
    const std::size_t map_size = index_mapping_.size();
    sycl::event copy_ev =
        queue.memcpy(mapping_dev.ptr(), index_mapping_.data(), map_size * sizeof(int));
    const int* map_ptr = mapping_dev.ptr();
    sycl::event remap_ev = queue.submit([&](sycl::handler& cgh) {
      cgh.depends_on({search_ev, copy_ev});
      cgh.parallel_for(sycl::range<1>(total_results), [=](sycl::id<1> idx) {
        const int raw = d_indices[idx[0]];
        if (raw >= 0 && static_cast<std::size_t>(raw) < map_size) {
          d_indices[idx[0]] = map_ptr[raw];
        }
      });
    });
    // Wait before destroying stack-local mapping_dev.
    remap_ev.wait_and_throw();
    return remap_ev;
  }

  return search_ev;
}

template <typename PointT, typename Dist>
sycl::event
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchAsync(
    const float* d_queries,
    std::size_t num_queries,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& dists,
    std::size_t query_stride_bytes,
    const std::vector<sycl::event>& deps) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || num_queries == 0 || k <= 0) {
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return getQueue().submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }
  if (!d_queries) {
    throw std::invalid_argument(
        "pcl::oneapi::KdTreeFLANN::nearestKSearchAsync: d_queries must not be null");
  }

  const int clamped_k = std::min(k, static_cast<int>(total_nr_points_));
  const std::size_t required = num_queries * static_cast<std::size_t>(clamped_k);

  if (indices.size() < required || dists.size() < required) {
    sycl::queue& queue = getQueue();
    const bool use_device_mem =
        (sycl::get_pointer_type(d_queries, queue.get_context()) ==
         sycl::usm::alloc::device);
    if (indices.size() < required) {
      if (use_device_mem) {
        indices.create(required, DEVICE_MEMORY, &queue);
      }
      else {
        indices.create(required, &queue);
      }
    }
    if (dists.size() < required) {
      if (use_device_mem) {
        dists.create(required, DEVICE_MEMORY, &queue);
      }
      else {
        dists.create(required, &queue);
      }
    }
  }

  return nearestKSearchAsync(d_queries,
                             num_queries,
                             clamped_k,
                             indices.ptr(),
                             dists.ptr(),
                             query_stride_bytes,
                             deps);
}

template <typename PointT, typename Dist>
sycl::event
pcl::oneapi::KdTreeFLANN<PointT, Dist>::nearestKSearchAsync(
    const PointCloudDevConstPtr& cloud,
    int k,
    pcl::oneapi::DeviceArray<int>& indices,
    pcl::oneapi::DeviceArray<float>& dists,
    const std::vector<sycl::event>& deps) const
{
  if (!flann_oneapi_index_ || total_nr_points_ == 0 || !cloud || cloud->empty() ||
      k <= 0) {
    if (deps.empty()) {
      return sycl::event{};
    }
    if (deps.size() == 1) {
      return deps.front();
    }
    return getQueue().submit([&](sycl::handler& cgh) {
      cgh.depends_on(deps);
      cgh.single_task([]() {});
    });
  }

  const bool default_xyz_rep = (dim_ == 3) && point_representation_ &&
                               (typeid(*point_representation_) ==
                                typeid(pcl::DefaultPointRepresentation<PointT>));
  if (detail::isDirectXyzLayout<PointT>() && default_xyz_rep) {
    sycl::queue& queue = getQueue();
    const auto ptr_type =
        sycl::get_pointer_type(cloud->points.ptr(), queue.get_context());
    if (ptr_type == sycl::usm::alloc::device || ptr_type == sycl::usm::alloc::shared) {
      return nearestKSearchAsync(reinterpret_cast<const float*>(cloud->points.ptr()),
                                 cloud->size(),
                                 k,
                                 indices,
                                 dists,
                                 sizeof(PointT),
                                 deps);
    }
  }

  // Fallback for custom PointRepresentation or non-standard point layout
  for (auto ev : deps) {
    ev.wait_and_throw();
  }
  nearestKSearch(cloud, k, indices, dists);
  return sycl::event{};
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearchImpl(
    const PointCloudType& cloud,
    double radius,
    std::vector<std::vector<int>>& k_indices,
    std::vector<std::vector<float>>& k_sqr_dists,
    unsigned int max_nn)
{

  ::flann::Matrix<float> query_mat(
      new float[cloud->size() * dim_], cloud->size(), dim_);

  convertCloudToArray(cloud, query_mat);

  // Has max_nn been set properly?
  if (max_nn == 0 || max_nn > total_nr_points_)
    max_nn = total_nr_points_;

  ::flann::SearchParams params(param_radius_);
  if (max_nn == total_nr_points_)
    params.max_neighbors = -1; // return all neighbors in radius
  else
    params.max_neighbors = max_nn;

  int neighbors_in_radius;
  sycl::queue& q = getQueue();

  if (params.sorted) {
    // FLANN sort is very slow.  Use internal segmented sort
    params.sorted = false;
    if (q.get_device().is_gpu()) {
      ::flann::SearchParams count_params(params);
      count_params.max_neighbors = 0;
      ::flann::Matrix<int> empty_indices;
      ::flann::Matrix<float> empty_distances;
      ::flann::Matrix<int> empty_splits;
      const std::size_t output_capacity =
          flann_oneapi_index_->radiusSearch(query_mat,
                                            empty_indices,
                                            empty_distances,
                                            empty_splits,
                                            static_cast<float>(radius * radius),
                                            count_params);

      ::flann::Matrix<int> non_sort_indices(
          sycl::malloc_shared<int>(output_capacity, q), output_capacity, 1);
      ::flann::Matrix<float> non_sort_distances(
          sycl::malloc_shared<float>(output_capacity, q), output_capacity, 1);
      ::flann::Matrix<int> splits(
          sycl::malloc_shared<int>(cloud->size() + 1, q), cloud->size() + 1, 1);

      neighbors_in_radius =
          flann_oneapi_index_->radiusSearch(query_mat,
                                            non_sort_indices,
                                            non_sort_distances,
                                            splits,
                                            static_cast<float>(radius * radius),
                                            params);

      k_indices.resize(cloud->size());
      k_sqr_dists.resize(cloud->size());

      for (int i = 0; i < cloud->size(); i++) {
        const int begin = splits[0][i];
        const int end = splits[0][i + 1];
        k_indices[i].assign(non_sort_indices.ptr() + begin,
                            non_sort_indices.ptr() + end);
        k_sqr_dists[i].assign(non_sort_distances.ptr() + begin,
                              non_sort_distances.ptr() + end);

        auto result_begin = ::oneapi::dpl::make_zip_iterator(k_sqr_dists[i].begin(),
                                                             k_indices[i].begin());
        tbb::parallel_sort(
            result_begin, result_begin + k_indices[i].size(), [](auto lhs, auto rhs) {
              return std::get<0>(lhs) < std::get<0>(rhs);
            });
      }

      sycl::free(non_sort_indices.ptr(), q);
      sycl::free(non_sort_distances.ptr(), q);
      sycl::free(splits.ptr(), q);
    }
    else {
      neighbors_in_radius =
          flann_oneapi_index_->radiusSearch(query_mat,
                                            k_indices,
                                            k_sqr_dists,
                                            static_cast<float>(radius * radius),
                                            params);

      tbb::parallel_for(tbb::blocked_range<size_t>(0, cloud->size()),
                        [&](const tbb::blocked_range<size_t>& range) {
                          for (int i = range.begin(); i < range.end(); i++) {
                            auto input_begin = ::oneapi::dpl::make_zip_iterator(
                                k_sqr_dists[i].data(), k_indices[i].data());

                            tbb::parallel_sort(input_begin,
                                               input_begin + k_indices[i].size(),
                                               [](auto lhs, auto rhs) {
                                                 return std::get<0>(lhs) <
                                                        std::get<0>(rhs);
                                               });
                          }
                        });
    }
  }
  else {
    // No sort option
    neighbors_in_radius = flann_oneapi_index_->radiusSearch(
        query_mat, k_indices, k_sqr_dists, static_cast<float>(radius * radius), params);
  }

  delete[] query_mat.ptr();
  return neighbors_in_radius;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearch(
    const PointCloudConstPtr& cloud,
    double radius,
    std::vector<std::vector<int>>& k_indices,
    std::vector<std::vector<float>>& k_sqr_dists,
    unsigned int max_nn)
{
  return radiusSearchImpl(cloud, radius, k_indices, k_sqr_dists, max_nn);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearch(
    const PointCloudDevConstPtr& cloud,
    double radius,
    std::vector<std::vector<int>>& k_indices,
    std::vector<std::vector<float>>& k_sqr_dists,
    unsigned int max_nn)
{
  return radiusSearchImpl(cloud, radius, k_indices, k_sqr_dists, max_nn);
}

template <typename PointT, typename Dist>
template <typename PointCloudType>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearchImpl(
    const PointCloudType& cloud,
    double radius,
    std::vector<int>& k_indices,
    std::vector<float>& k_sqr_dists,
    std::vector<int>& k_segments,
    unsigned int start,
    unsigned int end,
    unsigned int max_nn)
{
  auto process_size = end - start;
  ::flann::Matrix<float> query_mat(new float[process_size * dim_], process_size, dim_);
  float* cloud_ptr = query_mat.ptr();
  for (std::size_t cloud_index = start; cloud_index < end; ++cloud_index) {
    // Check if the point is invalid
    if (!point_representation_->isValid((*cloud)[cloud_index])) {
      continue;
    }
    point_representation_->vectorize((*cloud)[cloud_index], cloud_ptr);
    cloud_ptr += dim_;
  }

  // Has max_nn been set properly?
  if (max_nn == 0 || max_nn > total_nr_points_)
    max_nn = total_nr_points_;

  ::flann::SearchParams params(param_radius_);
  if (max_nn == total_nr_points_)
    params.max_neighbors = -1; // return all neighbors in radius
  else
    params.max_neighbors = max_nn;

  int neighbors_in_radius =
      flann_oneapi_index_->radiusSearch(query_mat,
                                        k_indices,
                                        k_sqr_dists,
                                        k_segments,
                                        static_cast<float>(radius * radius),
                                        params);

  delete[] query_mat.ptr();
  return neighbors_in_radius;
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearch(const PointCloudConstPtr& cloud,
                                                     double radius,
                                                     std::vector<int>& k_indices,
                                                     std::vector<float>& k_sqr_dists,
                                                     std::vector<int>& k_segments,
                                                     unsigned int start,
                                                     unsigned int end,
                                                     unsigned int max_nn)
{
  return radiusSearchImpl(
      cloud, radius, k_indices, k_sqr_dists, k_segments, start, end, max_nn);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::radiusSearch(const PointCloudDevConstPtr& cloud,
                                                     double radius,
                                                     std::vector<int>& k_indices,
                                                     std::vector<float>& k_sqr_dists,
                                                     std::vector<int>& k_segments,
                                                     unsigned int start,
                                                     unsigned int end,
                                                     unsigned int max_nn)
{
  return radiusSearchImpl(
      cloud, radius, k_indices, k_sqr_dists, k_segments, start, end, max_nn);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::fixedRadiusSearch(
    const PointCloudConstPtr& query,
    std::vector<int>& k_indices,
    std::vector<float>& k_sqr_dists,
    std::vector<int>& k_segments)
{
  if (fixed_radius_index_ == nullptr)
    return -1;

  return fixed_radius_index_->radiusSearch(
      query, k_indices, k_sqr_dists, k_segments, 0, query->size(), sorted_);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::fixedRadiusSearch(
    const PointCloudDevConstPtr& query,
    // double radius,
    DeviceArray<int>& k_indices,
    DeviceArray<float>& k_sqr_dists,
    DeviceArray<int>& k_segments)
{
  if (fixed_radius_index_ == nullptr)
    return -1;

  // radius param will ignore
  //(void) radius;

  return fixed_radius_index_->radiusSearch(
      query, k_indices, k_sqr_dists, k_segments, 0, query->size(), sorted_);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::fixedRadiusSearch(
    const PointCloudDevConstPtr& query,
    DeviceArray<int>& k_indices,
    DeviceArray<float>& k_sqr_dists,
    DeviceArray<int>& k_segments,
    const int start,
    const int end)
{
  if (fixed_radius_index_ == nullptr)
    return -1;
  return fixed_radius_index_->radiusSearch(
      query, k_indices, k_sqr_dists, k_segments, start, end, sorted_);
}

template <typename PointT, typename Dist>
int
pcl::oneapi::KdTreeFLANN<PointT, Dist>::fixedRadiusSearch(
    const PointCloudDevConstPtr& query,
    const std::vector<int32_t>& query_row_splits,
    DeviceArray<int>& k_indices,
    DeviceArray<float>& k_sqr_dists,
    DeviceArray<int>& k_segments)
{
  if (fixed_radius_index_ == nullptr)
    return -1;

  return fixed_radius_index_->radiusSearch(
      query, query_row_splits, k_indices, k_sqr_dists, k_segments, sorted_);
}

#define PCL_INSTANTIATE_OneAPI_KdTreeFLANN(T)                                          \
  template class PCL_EXPORTS pcl::oneapi::KdTreeFLANN<T>;

#endif // #ifndef _PCL_ONEAPI_KDTREE_IMPL_FLANN_H_
