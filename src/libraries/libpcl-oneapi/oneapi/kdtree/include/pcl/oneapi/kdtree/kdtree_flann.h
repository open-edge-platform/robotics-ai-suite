/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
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
 * $Id: kdtree_flann.h 36261 2011-02-26 01:34:42Z mariusm $
 *
 */

#pragma once

#include <pcl/kdtree/kdtree.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/point_cloud.h>

#include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
#include <flann/flann.hpp>
#include <flann/util/params.h>

#include <type_traits>

// Forward declarations
namespace flann {
template <typename T>
struct L2_Simple;
template <typename T>
class Index;
} // namespace flann

namespace pcl {
namespace oneapi {
namespace detail {
// Helper struct to create a compatible Matrix and copy data back when needed
// Replace using if constexpr in C++17
template <typename IndexT>
struct compat_with_flann : std::false_type {};

template <>
struct compat_with_flann<std::size_t> : std::true_type {};

template <typename IndexT>
using CompatWithFlann = std::enable_if_t<compat_with_flann<IndexT>::value, bool>;
template <typename IndexT>
using NotCompatWithFlann = std::enable_if_t<!compat_with_flann<IndexT>::value, bool>;
} // namespace detail

template <typename PointT>
class FixedRadiusIndex;
/**
 * @brief Comaptibility template function to allow use of various types of indices with
 * FLANN
 * @details Template is used for all params to not constrain any FLANN side capability
 * @param[in,out] index A index searcher, of type ::flann::Index<Dist> or similar, where
 * Dist is a template for computing distance between 2 points
 * @param[in] query A ::flann::Matrix<float> or compatible matrix representation of the
 * query point
 * @param[out] indices Indices found in radius
 * @param[out] dists Computed distance matrix
 * @param[in] radius Threshold for consideration
 * @param[in] params Any parameters to pass to the radius_search call
 */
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
              const SearchParams& params);

/**
 * @brief Comaptibility template function to allow use of various types of indices with
 * FLANN
 * @details Template is used for all params to not constrain any FLANN side capability
 * @param[in,out] index A index searcher, of type ::flann::Index<Dist> or similar, where
 * Dist is a template for computing distance between 2 points
 * @param[in] query A ::flann::Matrix<float> or compatible matrix representation of the
 * query point
 * @param[out] indices Neighboring k indices found
 * @param[out] dists Computed distance matrix
 * @param[in] k Number of neighbors to search for
 * @param[in] params Any parameters to pass to the knn_search call
 */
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
           const SearchParams& params);

/** \brief KdTreeFLANN is a generic type of 3D spatial locator using kD-tree structures.
 * The class is making use of the FLANN (Fast Library for Approximate Nearest Neighbor)
 * project by Marius Muja and David Lowe.
 *
 * \author Radu B. Rusu, Marius Muja
 * \ingroup kdtree
 */
template <typename PointT, typename Dist = ::flann::L2_Simple<float>>
class PCL_EXPORTS KdTreeFLANN : public pcl::KdTree<PointT> {
public:
  using KdTree<PointT>::input_;
  using KdTree<PointT>::indices_;
  using KdTree<PointT>::epsilon_;
  using KdTree<PointT>::sorted_;
  using KdTree<PointT>::point_representation_;
  using KdTree<PointT>::nearestKSearch;
  using KdTree<PointT>::radiusSearch;

  using PointCloud = typename KdTree<PointT>::PointCloud;
  using PointCloudConstPtr = typename KdTree<PointT>::PointCloudConstPtr;
  using PointCloudDev = pcl::oneapi::PointCloudDev<PointT>;
  using PointCloudDevConstPtr = typename PointCloudDev::ConstPtr;

  using IndicesPtr = shared_ptr<Indices>;
  using IndicesConstPtr = shared_ptr<const Indices>;

  using IndicesDev = typename pcl::oneapi::DeviceArray<index_t>;
  using IndicesDevPtr = shared_ptr<IndicesDev>;
  using IndicesDevConstPtr = shared_ptr<const IndicesDev>;

  using OneAPIIndex = ::flann::KDTreeOneAPI3dIndex<Dist>;

  using FixedIndex = pcl::oneapi::FixedRadiusIndex<PointT>;
  // Boost shared pointers
  using Ptr = shared_ptr<KdTreeFLANN<PointT, Dist>>;
  using ConstPtr = shared_ptr<const KdTreeFLANN<PointT, Dist>>;

  /** \brief Default Constructor for KdTreeFLANN.
   * \param[in] sorted set to true if the application that the tree will be used for
   * requires sorted nearest neighbor indices (default). False otherwise.
   *
   * By setting sorted to false, the \ref radiusSearch operations will be faster.
   */
  KdTreeFLANN(bool sorted = true);

  inline void
  setQueue(sycl::queue& queue)
  {
    queue_ = &queue;
  }

  inline sycl::queue&
  getQueue() const
  {
    return queue_ ? *queue_ : getDefaultQueue();
  }

  /** \brief Copy constructor
   * \param[in] k the tree to copy into this
   */
  KdTreeFLANN(const KdTreeFLANN<PointT, Dist>& k);

  /** \brief Copy operator
   * \param[in] k the tree to copy into this
   */
  inline KdTreeFLANN<PointT, Dist>&
  operator=(const KdTreeFLANN<PointT, Dist>& k)
  {
    KdTree<PointT>::operator=(k);
    cloud_ = k.cloud_;
    index_mapping_ = k.index_mapping_;
    identity_mapping_ = k.identity_mapping_;
    dim_ = k.dim_;
    total_nr_points_ = k.total_nr_points_;
    param_k_ = k.param_k_;
    param_radius_ = k.param_radius_;
    flann_oneapi_index_ = k.flann_oneapi_index_;
    queue_ = k.queue_;
    return (*this);
  }

  /** \brief Set the search epsilon precision (error bound) for nearest neighbors
   * searches. \param[in] eps precision (error bound) for nearest neighbors searches
   */
  void
  setEpsilon(float eps) override;

  void
  setSortedResults(bool sorted);

  inline Ptr
  makeShared()
  {
    return Ptr(new KdTreeFLANN<PointT, Dist>(*this));
  }

  /** \brief Destructor for KdTreeFLANN.
   * Deletes all allocated data arrays and destroys the kd-tree structures.
   */
  ~KdTreeFLANN() { cleanup(); }

  /** \brief Get a pointer to the input point cloud dataset. */
  inline PointCloudDevConstPtr
  getInputCloudDev() const
  {
    return (input_device_);
  }

  /** \brief Provide a pointer to the input dataset.
   * \param[in] cloud the const boost shared pointer to a PointCloud message
   * \param[in] indices the point indices subset that is to be used from \a cloud - if
   * NULL the whole cloud is used
   */
  void
  setInputCloud(const PointCloudConstPtr& cloud,
                const IndicesConstPtr& indices = IndicesConstPtr()) override;
  void
  setInputCloud(const PointCloudDevConstPtr& cloud,
                const IndicesConstPtr& indices = IndicesConstPtr());

  /** \brief Build the KD-tree directly from a caller-owned USM float buffer with
   * optional byte stride (e.g. a custom 16-byte-aligned robotics point struct starting
   * with float x, y, z) without host staging or point-type conversion.
   *
   * \param[in] d_points device- or shared-USM pointer to point coordinates
   * \param[in] num_points number of points
   * \param[in] point_stride_bytes byte stride between consecutive points; 0 defaults
   * to tightly packed 3 floats (12 bytes). Must be >= 3 * sizeof(float) and a multiple
   * of sizeof(float) when non-zero.
   */
  void
  setInputCloud(const float* d_points,
                std::size_t num_points,
                std::size_t point_stride_bytes = 0);

  void
  setInputCloud(const PointCloudConstPtr& cloud, const double radius);

  void
  setInputCloud(const PointCloudDevConstPtr& cloud, const double radius);

  /** \brief Search for k-nearest neighbors for the given query point.
   *
   * \attention This method does not do any bounds checking for the input index
   * (i.e., index >= cloud.size () || index < 0), and assumes valid (i.e., finite) data.
   *
   * \param[in] point a given \a valid (i.e., finite) query point
   * \param[in] k the number of neighbors to search for
   * \param[out] k_indices the resultant indices of the neighboring points (must be
   * resized to \a k a priori!) \param[out] k_sqr_distances the resultant squared
   * distances to the neighboring points (must be resized to \a k a priori!) \return
   * number of neighbors found
   *
   * \exception asserts in debug mode if the index is not between 0 and the maximum
   * number of points
   */
  int
  nearestKSearch(const PointT& point,
                 unsigned int k,
                 Indices& k_indices,
                 std::vector<float>& k_sqr_distances) const override;

  int
  nearestKSearch(const PointCloudConstPtr& cloud,
                 int k,
                 std::vector<std::vector<int>>& indices,
                 std::vector<std::vector<float>>& distance);

  int
  nearestKSearch(const PointCloudDevConstPtr& cloud,
                 int k,
                 std::vector<std::vector<int>>& indices,
                 std::vector<std::vector<float>>& distance);

  int
  nearestKSearch(const PointCloudConstPtr& cloud,
                 int k,
                 std::vector<int>& indices,
                 std::vector<float>& distance);

  int
  nearestKSearch(const PointCloudDevConstPtr& cloud,
                 int k,
                 std::vector<int>& indices,
                 std::vector<float>& distance);

  int
  nearestKSearch(const PointCloudConstPtr& cloud,
                 int k,
                 pcl::oneapi::DeviceArray2D<int>& indices,
                 pcl::oneapi::DeviceArray2D<float>& distance);

  int
  nearestKSearch(const PointCloudDevConstPtr& cloud,
                 int k,
                 pcl::oneapi::DeviceArray2D<int>& indices,
                 pcl::oneapi::DeviceArray2D<float>& distance);

  int
  nearestKSearch(const PointCloudConstPtr& cloud,
                 int k,
                 pcl::oneapi::DeviceArray<int>& indices,
                 pcl::oneapi::DeviceArray<float>& distance,
                 pcl::oneapi::DeviceArray<int>& splits);

  int
  nearestKSearch(const PointCloudDevConstPtr& cloud,
                 int k,
                 pcl::oneapi::DeviceArray<int>& indices,
                 pcl::oneapi::DeviceArray<float>& distance,
                 pcl::oneapi::DeviceArray<int>& splits);

  /** \brief Perform device-resident k-nearest neighbor search using caller-owned USM
   * buffers without host staging or internal buffer allocations.
   *
   * \param[in] d_queries device- or shared-USM pointer to query coordinates (at least 3
   * floats per point)
   * \param[in] num_queries number of query points
   * \param[in] k number of nearest neighbors to search for per query
   * \param[out] d_indices caller-owned device- or shared-USM output buffer of at least
   * \a num_queries * \a k elements (row-major, tightly packed)
   * \param[out] d_dists caller-owned device- or shared-USM output buffer of at least
   * \a num_queries * \a k squared distances (row-major, tightly packed)
   * \param[in] query_stride_bytes byte stride between consecutive query points; 0
   * defaults to tightly packed 3 floats (12 bytes). Must be >= 3 * sizeof(float) and a
   * multiple of sizeof(float) when non-zero.
   * \return total number of neighbor entries written (\a num_queries * clamped \a k),
   * or 0 if the tree or query set is empty / invalid.
   */
  int
  nearestKSearch(const float* d_queries,
                 std::size_t num_queries,
                 int k,
                 int* d_indices,
                 float* d_dists,
                 std::size_t query_stride_bytes = 0) const;

  /** \brief Perform device-resident k-nearest neighbor search using a caller-owned USM
   * query pointer and reusable DeviceArray output buffers.
   *
   * Existing \a indices and \a dists allocations are reused without reallocation
   * whenever their size is already >= \a num_queries * clamped \a k.
   */
  int
  nearestKSearch(const float* d_queries,
                 std::size_t num_queries,
                 int k,
                 pcl::oneapi::DeviceArray<int>& indices,
                 pcl::oneapi::DeviceArray<float>& dists,
                 std::size_t query_stride_bytes = 0) const;

  /** \brief Perform device-resident k-nearest neighbor search directly on a
   * PointCloudDev using reusable DeviceArray output buffers without host staging.
   */
  int
  nearestKSearch(const PointCloudDevConstPtr& cloud,
                 int k,
                 pcl::oneapi::DeviceArray<int>& indices,
                 pcl::oneapi::DeviceArray<float>& dists) const;

  /** \brief Asynchronously enqueue a device-resident k-nearest neighbor search using
   * caller-owned USM buffers without host staging, internal allocations, or blocking
   * waits.
   *
   * \param[in] d_queries device- or shared-USM pointer to finite query coordinates
   * \param[in] num_queries number of query points
   * \param[in] k number of nearest neighbors to search for per query
   * \param[out] d_indices caller-owned device- or shared-USM output buffer of at least
   * \a num_queries * clamped \a k elements (row-major, tightly packed)
   * \param[out] d_dists caller-owned device- or shared-USM output buffer of at least
   * \a num_queries * clamped \a k squared distances (row-major, tightly packed)
   * \param[in] query_stride_bytes byte stride between consecutive query points; 0
   * defaults to tightly packed 3 floats (12 bytes)
   * \param[in] deps optional SYCL events that must complete before the search runs
   * \return SYCL event representing completion of the kNN search
   */
  sycl::event
  nearestKSearchAsync(const float* d_queries,
                      std::size_t num_queries,
                      int k,
                      int* d_indices,
                      float* d_dists,
                      std::size_t query_stride_bytes = 0,
                      const std::vector<sycl::event>& deps = {}) const;

  /** \brief Asynchronously enqueue a device-resident k-nearest neighbor search using a
   * caller-owned USM query pointer and reusable DeviceArray output buffers.
   */
  sycl::event
  nearestKSearchAsync(const float* d_queries,
                      std::size_t num_queries,
                      int k,
                      pcl::oneapi::DeviceArray<int>& indices,
                      pcl::oneapi::DeviceArray<float>& dists,
                      std::size_t query_stride_bytes = 0,
                      const std::vector<sycl::event>& deps = {}) const;

  /** \brief Asynchronously enqueue a device-resident k-nearest neighbor search directly
   * on a PointCloudDev using reusable DeviceArray output buffers without host staging.
   */
  sycl::event
  nearestKSearchAsync(const PointCloudDevConstPtr& cloud,
                      int k,
                      pcl::oneapi::DeviceArray<int>& indices,
                      pcl::oneapi::DeviceArray<float>& dists,
                      const std::vector<sycl::event>& deps = {}) const;

  /** \brief Search for all the nearest neighbors of the query point in a given radius.
   *
   * \attention This method does not do any bounds checking for the input index
   * (i.e., index >= cloud.size () || index < 0), and assumes valid (i.e., finite) data.
   *
   * \param[in] point a given \a valid (i.e., finite) query point
   * \param[in] radius the radius of the sphere bounding all of p_q's neighbors
   * \param[out] k_indices the resultant indices of the neighboring points
   * \param[out] k_sqr_distances the resultant squared distances to the neighboring
   * points \param[in] max_nn if given, bounds the maximum returned neighbors to this
   * value. If \a max_nn is set to 0 or to a number higher than the number of points in
   * the input cloud, all neighbors in \a radius will be returned. \return number of
   * neighbors found in radius
   *
   * \exception asserts in debug mode if the index is not between 0 and the maximum
   * number of points
   */
  int
  radiusSearch(const PointT& point,
               double radius,
               Indices& k_indices,
               std::vector<float>& k_sqr_distances,
               unsigned int max_nn = 0) const override;
  int
  radiusSearch(const PointCloudConstPtr& cloud,
               double radius,
               std::vector<std::vector<int>>& k_indices,
               std::vector<std::vector<float>>& k_sqr_dists,
               unsigned int max_nn = 0);

  int
  radiusSearch(const PointCloudDevConstPtr& cloud,
               double radius,
               std::vector<std::vector<int>>& k_indices,
               std::vector<std::vector<float>>& k_sqr_dists,
               unsigned int max_nn = 0);

  int
  radiusSearch(const PointCloudConstPtr& cloud,
               double radius,
               std::vector<int>& k_indices,
               std::vector<float>& k_sqr_dists,
               std::vector<int>& k_segments,
               unsigned int start,
               unsigned int end,
               unsigned int max_nn = 0);

  int
  radiusSearch(const PointCloudDevConstPtr& cloud,
               double radius,
               std::vector<int>& k_indices,
               std::vector<float>& k_sqr_dists,
               std::vector<int>& k_segments,
               unsigned int start,
               unsigned int end,
               unsigned int max_nn = 0);

  int
  fixedRadiusSearch(const PointCloudConstPtr& query,
                    std::vector<int>& k_indices,
                    std::vector<float>& k_sqr_dists,
                    std::vector<int>& k_segments);

  int
  fixedRadiusSearch(const PointCloudDevConstPtr& query,
                    //  double radius,
                    DeviceArray<int>& k_indices,
                    DeviceArray<float>& k_sqr_dists,
                    DeviceArray<int>& k_segments);

  int
  fixedRadiusSearch(const PointCloudDevConstPtr& query,
                    DeviceArray<int>& k_indices,
                    DeviceArray<float>& k_sqr_dists,
                    DeviceArray<int>& k_segments,
                    const int start,
                    const int end);

  int
  fixedRadiusSearch(const PointCloudDevConstPtr& query,
                    const std::vector<int>& query_splits,
                    DeviceArray<int>& k_indices,
                    DeviceArray<float>& k_sqr_dists,
                    DeviceArray<int>& k_segments);

private:
  /** \brief Internal cleanup method. */
  void
  cleanup();

  template <typename PointCloudType, typename IndicesType>
  void
  setInputCloudImpl(const PointCloudType& cloud, const IndicesType& indices);

  template <typename PointCloudType>
  void
  setInputCloudImpl(const PointCloudType& cloud, const double radius);

  /** \brief Converts a PointCloud to the internal FLANN point array representation.
   * Returns the number of points. \param cloud the PointCloud
   */
  template <typename CloudT>
  void
  convertCloudToArray(const CloudT& cloud);

  /** \brief Converts a PointCloud with a given set of indices to the internal FLANN
   * point array representation. Returns the number of points. \param[in] cloud the
   * PointCloud data \param[in] indices the point cloud indices
   */
  template <typename CloudT>
  void
  convertCloudToArray(const CloudT& cloud, const Indices& indices);

  /** \brief Converts a PointCloud to the internal FLANN point array representation.
   * Returns the number of points. \param cloud the PointCloud
   */
  template <typename CloudT>
  void
  convertCloudToArray(const CloudT& cloud, ::flann::Matrix<float>& device_cloud);

  template <typename PointCloudType>
  int
  radiusSearchImpl(const PointCloudType& cloud,
                   double radius,
                   std::vector<std::vector<int>>& k_indices,
                   std::vector<std::vector<float>>& k_sqr_dists,
                   unsigned int max_nn = 0);

  template <typename PointCloudType>
  int
  radiusSearchImpl(const PointCloudType& cloud,
                   double radius,
                   std::vector<int>& k_indices,
                   std::vector<float>& k_sqr_dists,
                   std::vector<int>& k_segments,
                   unsigned int start,
                   unsigned int end,
                   unsigned int max_nn = 0);

  template <typename PointCloudType>
  int
  nearestKSearchImpl(const PointCloudType& cloud,
                     int k,
                     std::vector<std::vector<int>>& indices,
                     std::vector<std::vector<float>>& distance);

  template <typename PointCloudType>
  int
  nearestKSearchImpl(const PointCloudType& cloud,
                     int k,
                     std::vector<int>& indices,
                     std::vector<float>& distance);

  template <typename PointCloudType>
  int
  nearestKSearchImpl(const PointCloudType& cloud,
                     int k,
                     pcl::oneapi::DeviceArray2D<int>& indices,
                     pcl::oneapi::DeviceArray2D<float>& distance);

  template <typename PointCloudType>
  int
  nearestKSearchImpl(const PointCloudType& cloud,
                     int k,
                     pcl::oneapi::DeviceArray<int>& indices,
                     pcl::oneapi::DeviceArray<float>& distance,
                     pcl::oneapi::DeviceArray<int>& splits);

private:
  /** \brief Class getName method. */
  std::string
  getName() const override
  {
    return ("KdTreeFLANN");
  }

  PointCloudDevConstPtr input_device_;

  /** \brief Internal pointer to data. TODO: replace with std::shared_ptr<float[]> with
   * C++17*/
  std::shared_ptr<float> cloud_;

  /** \brief mapping between internal and external indices. */
  std::vector<int> index_mapping_;

  /** \brief whether the mapping between internal and external indices is identity */
  bool identity_mapping_;

  /** \brief Tree dimensionality (i.e. the number of dimensions per point). */
  int dim_;

  /** \brief The total size of the data (either equal to the number of points in the
   * input cloud or to the number of indices - if passed). */
  uindex_t total_nr_points_;

  /** \brief The KdTree search parameters for K-nearest neighbors. */
  ::flann::SearchParams param_k_;

  /** \brief The KdTree search parameters for radius search. */
  ::flann::SearchParams param_radius_;

  /** \brief A FLANN oneAPI index object. */
  std::shared_ptr<OneAPIIndex> flann_oneapi_index_;
  std::shared_ptr<FixedIndex> fixed_radius_index_;
  sycl::queue* queue_;
};

} // namespace oneapi
} // namespace pcl

#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/kdtree/impl/kdtree_flann.hpp>
#endif
