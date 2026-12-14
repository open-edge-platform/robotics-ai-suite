/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2011, Willow Garage, Inc.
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
 */

#pragma once

#include <sycl/sycl.hpp>

#include <random>
// #include <pcl/pcl_macros.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h> // for Search
#include <pcl/oneapi/point_cloud.h>
#include <pcl/oneapi/surface/processing.h>
#include <pcl/point_types.h>

#include <memory>

namespace pcl {
namespace oneapi {
struct MLSResult {
  enum ProjectionMethod { NONE, SIMPLE, ORTHOGONAL };

  struct ProjectionResults {
    ProjectionResults() : u(0.0f), v(0.0f) {}
    float u; /**< \brief The u-coordinate of the projected point in local MLS frame. */
    float v; /**< \brief The v-coordinate of the projected point in local MLS frame. */
    sycl::float3 point;  /**< \brief The projected point. */
    sycl::float3 normal; /**< \brief The projected point's normal. */
  };

  struct Displacement {
    float u;
    float v;
  };

  inline MLSResult()
  : query_point_(DeviceArray<sycl::float3>{})
  , nn_indices_(DeviceArray<int>{})
  , nn_splits_(DeviceArray<int>{})
  , P_weight_Pt_(DeviceArray<float>{})
  , mean_(DeviceArray<sycl::float3>{})
  , plane_normal_(DeviceArray<sycl::float3>{})
  , u_axis_(DeviceArray<sycl::float3>{})
  , v_axis_(DeviceArray<sycl::float3>{})
  , c_vec_(DeviceArray<float>{})
  , c_vec_map_(DeviceArray<int>{})
  , curvature_(DeviceArray<float>{})
  , num_neighbors_(DeviceArray<int>{})
  , u_v_coord_(DeviceArray<Displacement>{})
  , query_count_(0)
  , order_(0)
  , q_(&pcl::oneapi::getDefaultQueue())
  {}

  /**
   * \brief Project a point along the MLS plane normal to the polynomial surface.
   * \param[in] u The u-coordinate of the point in local MLS frame.
   * \param[in] v The v-coordinate of the point in local MLS frame.
   * \return The ProjectionResults for the input data.
   * \note If the MLSResults does not contain polynomial data it projects the point onto
   * the mls plane.
   */
  inline void
  projectPointSimpleToPolynomialSurface(DeviceArray<ProjectionResults>& proj,
                                        const DeviceArray<Displacement>& disp);

  /**
   * \brief Project a point using the specified method.
   * \param[in] pt The point to be project.
   * \param[in] method The projection method to be used.
   * \param[in] required_neighbors The minimum number of neighbors required.
   * \note If required_neighbors is 0 then any number of neighbors is allowed.
   * \note If required_neighbors is not satisfied it projects to the mls plane.
   * \return The MLSProjectionResults for the input data.
   */
  template <typename PointT>
  inline void
  projectPoint(const DeviceArray<PointT>& pt,
               const DeviceArray<int>& index,
               const ProjectionMethod method,
               int required_neighbors,
               DeviceArray<ProjectionResults>& proj);

  /**
   * \brief Project the query point used to generate the mls surface about using the
   * specified method.
   * \param[in] method The projection method to be used.
   * \param[in] required_neighbors The minimum number of neighbors required.
   * \return The ProjectionResults for the input data.
   */
  void
  projectQueryPoint(ProjectionMethod method, DeviceArray<ProjectionResults>& proj);

  /**
   * \brief Project a point with random uniform density
   */
  inline void
  projectRandomUniformDensity(const ProjectionMethod method,
                              const DeviceArray<int>& density_map,
                              const DeviceArray<int>& point_map,
                              const DeviceArray<float>& random_u,
                              const DeviceArray<float>& random_v,
                              DeviceArray<ProjectionResults>& proj);

  /** \brief Smooth a given point and its neighborhood using Moving Least Squares.
   * \param[in] cloud the input cloud, used together with index and nn_indices
   * \param[in] index the index of the query point in the input cloud
   * \param[in] nn_indices the set of nearest neighbors indices for pt
   * \param[in] search_radius the search radius used to find nearest neighbors for pt
   * \param[in] polynomial_order the order of the polynomial to fit to the nearest
   * neighbors
   * \param[in] weight_func defines the weight function for the polynomial fit
   */
  template <typename PointT>
  void
  computeMLSSurface(const pcl::oneapi::PointCloudDev<PointT>& cloud,
                    const std::vector<int>& nn_indices,
                    const std::vector<int>& nn_splits,
                    double search_radius,
                    const int polynomial_order = 2);

  void
  setDevice(sycl::queue& queue)
  {
    q_ = &queue;
  };

  template <typename PointT>
  void
  convertQueryBuffer(const pcl::oneapi::PointCloudDev<PointT>& cloud,
                     const std::vector<int>& query_indices);

  DeviceArray<sycl::float3> query_point_;
  DeviceArray<int> nn_indices_;
  DeviceArray<int> nn_splits_;
  DeviceArray<float> P_weight_Pt_;
  DeviceArray<sycl::float3> mean_; /**< \brief The mean point of all the neighbors. */
  DeviceArray<sycl::float3>
      plane_normal_; /**< \brief The normal of the local plane of the query point. */
  DeviceArray<sycl::float3>
      u_axis_; /**< \brief The axis corresponding to the u-coordinates of the local
                  plane of the query point. */
  DeviceArray<sycl::float3>
      v_axis_; /**< \brief The axis corresponding to the v-coordinates of the local
                  plane of the query point. */
  DeviceArray<float>
      c_vec_; /**< \brief The polynomial coefficients Example: z = c_vec[0] + c_vec[1]*v
                 + c_vec[2]*v^2 + c_vec[3]*u + c_vec[4]*u*v + c_vec[5]*u^2 */
  DeviceArray<int> c_vec_map_;
  DeviceArray<float> curvature_;
  DeviceArray<int>
      num_neighbors_; /**< \brief Number of neighbors for each query point */
  DeviceArray<Displacement> u_v_coord_;

  int query_count_;

  int order_;
  sycl::queue* q_; /** \brief non-owning queue for HW job submission */
};

template <typename PointInT, typename PointOutT>
class PCL_EXPORTS MovingLeastSquares
: public CloudSurfaceProcessing<PointInT, PointOutT> {
public:
  using pcl::oneapi::PCLBase<PointInT>::input_;
  using pcl::oneapi::PCLBase<PointInT>::indices_;
  using pcl::oneapi::PCLBase<PointInT>::initCompute;
  using pcl::oneapi::PCLBase<PointInT>::deinitCompute;

  using KdTree = pcl::oneapi::KdTreeFLANN<PointInT>;
  using KdTreePtr = shared_ptr<pcl::oneapi::KdTreeFLANN<PointInT>>;
  using NormalCloud = pcl::PointCloud<pcl::Normal>;
  using NormalCloudPtr = NormalCloud::Ptr;

  using PointCloudOut = pcl::PointCloud<PointOutT>;
  using PointCloudOutPtr = typename PointCloudOut::Ptr;
  using PointCloudOutConstPtr = typename PointCloudOut::ConstPtr;

  using PointCloudIn = pcl::PointCloud<PointInT>;
  using PointCloudInPtr = typename PointCloudIn::Ptr;
  using PointCloudInConstPtr = typename PointCloudIn::ConstPtr;

  using PointCloudDevIn = pcl::oneapi::PointCloudDev<PointInT>;
  using PointCloudDevInPtr = typename PointCloudDevIn::Ptr;
  using PointCloudDevInConstPtr = typename PointCloudDevIn::ConstPtr;

  enum UpsamplingMethod {
    NONE, /**< \brief No upsampling will be done, only the input points will be
             projected to their own MLS surfaces. */
    DISTINCT_CLOUD,     /**< \brief Project the points of the distinct cloud to the MLS
                           surface. */
    SAMPLE_LOCAL_PLANE, /**< \brief The local plane of each input point will be sampled
                           in a circular fashion using the \ref upsampling_radius_ and
                           the \ref upsampling_step_ parameters. */
    RANDOM_UNIFORM_DENSITY, /**< \brief The local plane of each input point will be
                               sampled using an uniform random distribution such that
                               the density of points is constant throughout the cloud -
                               given by the \ref desired_num_points_in_radius_
                               parameter. */
    VOXEL_GRID_DILATION /**< \brief The input cloud will be inserted into a voxel grid
                           with voxels of size \ref voxel_size_; this voxel grid will be
                           dilated \ref dilation_iteration_num_ times and the resulting
                           points will be projected to the MLS surface of the closest
                           point in the input cloud; the result is a point cloud with
                           filled holes and a constant point density. */
  };

  MovingLeastSquares()
  : CloudSurfaceProcessing<PointInT, PointOutT>()
  , q_(&pcl::oneapi::getDefaultQueue())
  , normals_()
  , distinct_cloud_()
  , tree_()
  , order_(2)
  , search_radius_(0.0)
  , sqr_gauss_param_(0.0)
  , compute_normals_(false)
  , upsample_method_(NONE)
  , upsampling_radius_(0.0)
  , upsampling_step_(0.0)
  , desired_num_points_in_radius_(0)
  , projection_method_(MLSResult::SIMPLE)
  , voxel_size_(1.0)
  , dilation_iteration_num_(0)
  , nr_coeff_()
  , block_size_(5000)
  , valid_()
  , nn_indices_remap_()
  , rng_uniform_distribution_() {};

  /** \brief Empty destructor */
  ~MovingLeastSquares() override = default;

  void
  setQueue(sycl::queue& queue)
  {
    q_ = &queue;
    if (tree_)
      tree_->setQueue(queue);
  }

  sycl::queue&
  getQueue() const
  {
    return *q_;
  }

  void
  process(PointCloudOut& output) override;

  void
  setInputCloud(const PointCloudDevInConstPtr& cloud) override
  {
    if (cloud->points.getQueue().get_context() != getQueue().get_context())
      throw std::invalid_argument(
          "The MLS input cloud and queue must share a SYCL context");
    input_ = cloud;
  }

  void
  setInputCloud(const PointCloudInConstPtr& cloud) override
  {
    PointCloudDev<PointInT> cloud_dev(cloud, &getQueue());

    input_ = cloud_dev.makeShared();
  }

  /** \brief Set whether the algorithm should also store the normals computed
   * \note This is optional, but need a proper output cloud type
   */
  inline void
  setComputeNormals(bool compute_normals)
  {
    compute_normals_ = compute_normals;
  }

  /** \brief Provide a pointer to the search object.
   * \param[in] tree a pointer to the spatial search object.
   */
  inline void
  setSearchMethod(const KdTreePtr& tree)
  {
    tree_ = tree;
  }

  /** \brief Get a pointer to the search method used. */
  inline KdTreePtr
  getSearchMethod() const
  {
    return (tree_);
  }

  /** \brief Set the order of the polynomial to be fit.
   * \param[in] order the order of the polynomial
   * \note Setting order > 1 indicates using a polynomial fit.
   */
  inline void
  setPolynomialOrder(int order)
  {
    order_ = order;
  }

  /** \brief Get the order of the polynomial to be fit. */
  inline int
  getPolynomialOrder() const
  {
    return (order_);
  }

  /** \brief Set the sphere radius that is to be used for determining the k-nearest
   * neighbors used for fitting.
   * \param[in] radius the sphere radius that is to contain all k-nearest neighbors
   * \note Calling this method resets the squared Gaussian parameter to radius * radius
   * !
   */
  void
  setSearchRadius(double radius);

  /** \brief Get the sphere radius used for determining the k-nearest neighbors. */
  inline double
  getSearchRadius() const
  {
    return (search_radius_);
  }

  /** \brief Set the parameter used for distance based weighting of neighbors (the
   * square of the search radius works best in general).
   * \param[in] sqr_gauss_param the squared Gaussian parameter
   */
  inline void
  setSqrGaussParam(double sqr_gauss_param)
  {
    sqr_gauss_param_ = sqr_gauss_param;
  }

  /** \brief Get the parameter for distance based weighting of neighbors. */
  inline double
  getSqrGaussParam() const
  {
    return (sqr_gauss_param_);
  }

  /** \brief Set the upsampling method to be used
   * \param method
   */
  inline void
  setUpsamplingMethod(UpsamplingMethod method)
  {
    upsample_method_ = method;
  }

  /** \brief Set the distinct cloud used for the DISTINCT_CLOUD upsampling method. */
  inline void
  setDistinctCloud(PointCloudInConstPtr distinct_cloud)
  {
    distinct_cloud_ = distinct_cloud;
  }

  /** \brief Get the distinct cloud used for the DISTINCT_CLOUD upsampling method. */
  inline PointCloudInConstPtr
  getDistinctCloud() const
  {
    return (distinct_cloud_);
  }

  /** \brief Set the radius of the circle in the local point plane that will be sampled
   *  \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   *  \param[in] radius the radius of the circle
   */
  inline void
  setUpsamplingRadius(double radius)
  {
    upsampling_radius_ = radius;
  }

  /** \brief Get the radius of the circle in the local point plane that will be sampled
   * \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   */
  inline double
  getUpsamplingRadius() const
  {
    return (upsampling_radius_);
  }

  /** \brief Set the step size for the local plane sampling
   * \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   * \param[in] step_size the step size
   */
  inline void
  setUpsamplingStepSize(double step_size)
  {
    upsampling_step_ = step_size;
  }

  /** \brief Get the step size for the local plane sampling
   * \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   */
  inline double
  getUpsamplingStepSize() const
  {
    return (upsampling_step_);
  }

  /** \brief Set the parameter that specifies the desired number of points within the
   * search radius
   * \note Used only in the case of RANDOM_UNIFORM_DENSITY upsampling
   * \param[in] desired_num_points_in_radius the desired number of points in the output
   * cloud in a sphere of radius \ref search_radius_ around each point
   */
  inline void
  setPointDensity(int desired_num_points_in_radius)
  {
    desired_num_points_in_radius_ = desired_num_points_in_radius;
  }

  /** \brief Get the parameter that specifies the desired number of points within the
   * search radius
   * \note Used only in the case of RANDOM_UNIFORM_DENSITY upsampling
   */
  inline int
  getPointDensity() const
  {
    return (desired_num_points_in_radius_);
  }

  /** \brief Set the voxel size for the voxel grid
   * \note Used only in the VOXEL_GRID_DILATION upsampling method
   * \param[in] voxel_size the edge length of a cubic voxel in the voxel grid
   */
  inline void
  setDilationVoxelSize(float voxel_size)
  {
    voxel_size_ = voxel_size;
  }

  /** \brief Get the voxel size for the voxel grid
   * \note Used only in the VOXEL_GRID_DILATION upsampling method
   */
  inline float
  getDilationVoxelSize() const
  {
    return (voxel_size_);
  }

  /** \brief Set the number of dilation steps of the voxel grid
   * \note Used only in the VOXEL_GRID_DILATION upsampling method
   * \param[in] iterations the number of dilation iterations
   */
  inline void
  setDilationIterations(int iterations)
  {
    dilation_iteration_num_ = iterations;
  }

  /** \brief Get the number of dilation steps of the voxel grid
   * \note Used only in the VOXEL_GRID_DILATION upsampling method
   */
  inline int
  getDilationIterations() const
  {
    return (dilation_iteration_num_);
  }

  /** \brief Set the method to be used when projection the point on to the MLS surface.
   * \param method
   * \note This is only used when polynomial fit is enabled.
   */
  inline void
  setProjectionMethod(MLSResult::ProjectionMethod method)
  {
    projection_method_ = method;
  }

  /** \brief Get the current projection method being used. */
  inline MLSResult::ProjectionMethod
  getProjectionMethod() const
  {
    return (projection_method_);
  }

  inline void
  setSearchBlockSize(int block_size)
  {
    block_size_ = block_size;
  }

protected:
  /** \brief Non-owning queue for MLS device work. */
  sycl::queue* q_;

  /** \brief The point cloud that will hold the estimated normals, if set. */
  NormalCloudPtr normals_;

  /** \brief The distinct point cloud that will be projected to the MLS surface. */
  PointCloudInConstPtr distinct_cloud_;

  /** \brief A pointer to the spatial search object. */
  KdTreePtr tree_;

  /** \brief The order of the polynomial to be fit. */
  int order_;

  /** \brief The nearest neighbors search radius for each point. */
  double search_radius_;

  /** \brief Parameter for distance based weighting of neighbors (search_radius_ *
   * search_radius_ works fine) */
  double sqr_gauss_param_;

  /** \brief Parameter that specifies whether the normals should be computed for the
   * input cloud or not */
  bool compute_normals_;

  /** \brief Parameter that specifies the upsampling method to be used */
  UpsamplingMethod upsample_method_;

  /** \brief Radius of the circle in the local point plane that will be sampled
   *  \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   */
  double upsampling_radius_;

  /** \brief Step size for the local plane sampling
   *  \note Used only in the case of SAMPLE_LOCAL_PLANE upsampling
   */
  double upsampling_step_;

  /** \brief Parameter that specifies the desired number of points within the search
   * radius
   *  \note Used only in the case of RANDOM_UNIFORM_DENSITY upsampling
   */
  int desired_num_points_in_radius_;

  /** \brief Stores the MLS result for each point in the input cloud
   *  \note Used only in the case of VOXEL_GRID_DILATION or DISTINCT_CLOUD upsampling
   */
  MLSResult mls_results_;

  /** \brief Parameter that specifies the projection method to be used. */
  MLSResult::ProjectionMethod projection_method_;

  /** \brief A minimalistic implementation of a voxel grid, necessary for the point
   * cloud upsampling
   * \note Used only in the case of VOXEL_GRID_DILATION upsampling
   */
  class MLSVoxelGrid {
  public:
    struct Leaf {
      Leaf() : valid(true) {}
      bool valid;
    };

    MLSVoxelGrid(PointCloudDevInConstPtr& cloud,
                 IndicesDevPtr& indices,
                 float voxel_size,
                 int dilation_iteration_num);

    void
    dilate();

    inline void
    getIndexIn1D(const Eigen::Vector3i& index, std::uint64_t& index_1d) const
    {
      index_1d = index[0] * data_size_ * data_size_ + index[1] * data_size_ + index[2];
    }

    inline void
    getIndexIn3D(std::uint64_t index_1d, Eigen::Vector3i& index_3d) const
    {
      index_3d[0] =
          static_cast<Eigen::Vector3i::Scalar>(index_1d / (data_size_ * data_size_));
      index_1d -= index_3d[0] * data_size_ * data_size_;
      index_3d[1] = static_cast<Eigen::Vector3i::Scalar>(index_1d / data_size_);
      index_1d -= index_3d[1] * data_size_;
      index_3d[2] = static_cast<Eigen::Vector3i::Scalar>(index_1d);
    }

    inline void
    getCellIndex(const Eigen::Vector3f& p, Eigen::Vector3i& index) const
    {
      for (int i = 0; i < 3; ++i)
        index[i] = static_cast<Eigen::Vector3i::Scalar>((p[i] - bounding_min_(i)) /
                                                        voxel_size_);
    }

    inline void
    getPosition(const std::uint64_t& index_1d, Eigen::Vector3f& point) const
    {
      Eigen::Vector3i index_3d;
      getIndexIn3D(index_1d, index_3d);
      for (int i = 0; i < 3; ++i)
        point[i] = static_cast<Eigen::Vector3f::Scalar>(index_3d[i]) * voxel_size_ +
                   bounding_min_[i];
    }

    using HashMap = std::map<std::uint64_t, Leaf>;
    HashMap voxel_grid_;
    Eigen::Vector4f bounding_min_, bounding_max_;
    std::uint64_t data_size_;
    float voxel_size_;
    PCL_MAKE_ALIGNED_OPERATOR_NEW
  };

  /** \brief Voxel size for the VOXEL_GRID_DILATION upsampling method */
  float voxel_size_;

  /** \brief Number of dilation steps for the VOXEL_GRID_DILATION upsampling method */
  int dilation_iteration_num_;

  /** \brief Number of coefficients, to be computed from the requested order.*/
  int nr_coeff_;

  int block_size_;

  std::vector<bool> valid_;

  // Eventually this will not need after restructure
  // Use for Dilation and Distict cloud upsampling only
  std::vector<int> nn_indices_remap_;

  /** \brief Collects for each point in output the corresponding point in the input. */
  PointIndicesPtr corresponding_input_indices_;

  /** \brief Smooth a given point and its neighborghood using Moving Least Squares.
   * \param[in] index the index of the query point in the input cloud
   * \param[in] nn_indices the set of nearest neighbors indices for pt
   * \param[out] projected_points the set of projected points around the query point
   * (in the case of upsampling method NONE, only the query point projected to its own
   * fitted surface will be returned, in the case of the other upsampling methods,
   * multiple points will be returned)
   * \param[out] projected_points_normals the normals corresponding to the projected
   * points
   * \param[out] corresponding_input_indices the set of indices with each point in
   * output having the corresponding point in input
   * \param[out] mls_result stores the MLS result for each point in the input cloud
   * (used only in the case of VOXEL_GRID_DILATION or DISTINCT_CLOUD upsampling)
   */
  void
  computeMLSPointNormal(const PointCloudDevInConstPtr& cloud,
                        const std::vector<int>& nn_indices,
                        const std::vector<int>& nn_splits,
                        const std::vector<int>& nn_query_indices,
                        PointCloudOut& projected_points,
                        NormalCloud& projected_points_normals,
                        PointIndices& corresponding_input_indices,
                        MLSResult& mls_result);

  /** \brief This is a helper function for adding projected points
   * \param[in] index the index of the query point in the input cloud
   * \param[in] point the projected point to be added
   * \param[in] normal the projected point's normal to be added
   * \param[in] curvature the projected point's curvature
   * \param[out] projected_points the set of projected points around the query point
   * \param[out] projected_points_normals the normals corresponding to the projected
   * points
   * \param[out] corresponding_input_indices the set of indices with each point in
   * output having the corresponding point in input
   */
  void
  addProjectedPointNormal(const DeviceArray<MLSResult::ProjectionResults> proj,
                          const DeviceArray<int>& query_map,
                          const DeviceArray<float>& curvature,
                          PointCloudOut& projected_points,
                          NormalCloud& projected_points_normals,
                          PointIndices& corresponding_input_indices) const;

  void
  copyMissingFields(const PointInT& point_in, PointOutT& point_out) const;

  /** \brief Abstract surface reconstruction method.
   * \param[out] output the result of the reconstruction
   */
  void
  performProcessing(PointCloudOut& output) override;

  /** \brief Perform upsampling for the distinct-cloud and voxel-grid methods
   * \param[out] output the result of the reconstruction
   */
  void
  performUpsampling(PointCloudOut& output);

private:
  /*
   * Use for Random Uniform Density only
   */
  PointCloudDevInConstPtr cloud_;
  DeviceArray<int> density_map_;
  DeviceArray<int> query_map_;
  DeviceArray<float> random_u_;
  DeviceArray<float> random_v_;

  /** \brief Random number generator algorithm. */
  mutable std::mt19937 rng_;

  /** \brief Random number generator using an uniform distribution of floats
   *  \note Used only in the case of RANDOM_UNIFORM_DENSITY upsampling
   */
  std::unique_ptr<std::uniform_real_distribution<>> rng_uniform_distribution_;

  /** \brief Abstract class get name method. */
  std::string
  getClassName() const
  {
    return ("MovingLeastSquares");
  }
};
} // namespace oneapi
} // namespace pcl

#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/surface/impl/mls.hpp>
#endif
