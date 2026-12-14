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
#ifndef PCL_ONEAPI_SURFACE_IMPL_MLS_HPP_
#define PCL_ONEAPI_SURFACE_IMPL_MLS_HPP_

#include <pcl/oneapi/common/common.h> // for getMinMax3D
#include <pcl/oneapi/common/device/centroid.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/surface/device/mls.hpp>
#include <pcl/oneapi/surface/mls.h>
#include <pcl/oneapi/utils/common.h>
#include <pcl/type_traits.h>

#include <Eigen/LU>

#include <memory>

#define GET_BLOCK_SIZE(t, blk) (t + blk - 1) / blk* blk
#define ROUND_UP(x, m) ((x) + (m - 1)) / m

template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::process(PointCloudOut& output)
{
  // Reset or initialize the collection of indices
  corresponding_input_indices_ = std::make_shared<PointIndices>();

  normals_ = std::make_shared<NormalCloud>();

  // Check if normals have to be computed/saved
  if (compute_normals_) {
    // Copy the header
    normals_->header = input_->header;
    // Clear the fields in case the method exits before computation
    normals_->width = normals_->height = 0;
    normals_->points.clear();
  }

  output.header = input_->header;
  output.width = output.height = 0;
  output.clear();

  if (search_radius_ <= 0 || sqr_gauss_param_ <= 0) {
    // PCL_ERROR ("[pcl::%s::process] Upsample method was set to DISTINCT_CLOUD, but no
    // distinct cloud was specified.\n", getClassName.c_str());
    return;
  }

  if (!initCompute())
    return;

  // Initialize the spatial locator
  if (!tree_) {
    setSearchMethod(std::make_shared<pcl::oneapi::KdTreeFLANN<PointInT>>(false));
    tree_->setQueue(getQueue());
    setSearchRadius(search_radius_);
  }

  switch (upsample_method_) {
  // Initialize random number generator if necessary
  case (RANDOM_UNIFORM_DENSITY): {
    std::random_device rd;
    rng_.seed(rd());
    const double tmp = search_radius_ / 2.0;
    rng_uniform_distribution_.reset(new std::uniform_real_distribution<>(-tmp, tmp));

    break;
  }
  case (VOXEL_GRID_DILATION):
  case (DISTINCT_CLOUD):
  default:
    break;
  }

  // Perform the actual surface reconstruction
  performProcessing(output);

  if (compute_normals_) {
    normals_->height = 1;
    normals_->width = normals_->size();

    for (std::size_t i = 0; i < output.size(); ++i) {
      using FieldList = typename pcl::traits::fieldList<PointOutT>::type;
      pcl::for_each_type<FieldList>(SetIfFieldExists<PointOutT, float>(
          output[i], "normal_x", (*normals_)[i].normal_x));
      pcl::for_each_type<FieldList>(SetIfFieldExists<PointOutT, float>(
          output[i], "normal_y", (*normals_)[i].normal_y));
      pcl::for_each_type<FieldList>(SetIfFieldExists<PointOutT, float>(
          output[i], "normal_z", (*normals_)[i].normal_z));
      pcl::for_each_type<FieldList>(SetIfFieldExists<PointOutT, float>(
          output[i], "curvature", (*normals_)[i].curvature));
    }
  }

  // Set proper widths and heights for the clouds
  output.height = 1;
  output.width = output.size();

  deinitCompute();
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::computeMLSPointNormal(
    const PointCloudDevInConstPtr& cloud,
    const std::vector<int>& nn_indices,
    const std::vector<int>& nn_splits,
    const std::vector<int>& nn_query_indices,
    PointCloudOut& projected_points,
    NormalCloud& projected_points_normals,
    PointIndices& corresponding_input_indices,
    MLSResult& mls_result)
{

  mls_result.setDevice(getQueue());
  mls_result.convertQueryBuffer(*cloud, nn_query_indices);
  mls_result.computeMLSSurface(*cloud, nn_indices, nn_splits, search_radius_, order_);

  switch (upsample_method_) {
  case (NONE): {
    DeviceArray<MLSResult::ProjectionResults> proj;
    mls_result.projectQueryPoint(projection_method_, proj);
    addProjectedPointNormal(proj,
                            DeviceArray<int>(),
                            mls_result.curvature_,
                            projected_points,
                            projected_points_normals,
                            corresponding_input_indices);
    break;
  }
  case (SAMPLE_LOCAL_PLANE): {
    std::vector<MLSResult::Displacement> disp_vec;

    // Uniformly sample a circle around the query point using the radius and step
    // parameters
    for (float u_disp = -static_cast<float>(upsampling_radius_);
         u_disp <= upsampling_radius_;
         u_disp += static_cast<float>(upsampling_step_))
      for (float v_disp = -static_cast<float>(upsampling_radius_);
           v_disp <= upsampling_radius_;
           v_disp += static_cast<float>(upsampling_step_))
        if (u_disp * u_disp + v_disp * v_disp <
            upsampling_radius_ * upsampling_radius_) {
          disp_vec.push_back({u_disp, v_disp});
        }

    DeviceArray<MLSResult::Displacement> disp_array(disp_vec.size(), &getQueue());

    disp_array.upload(disp_vec);

    DeviceArray<MLSResult::ProjectionResults> proj;
    mls_result.projectPointSimpleToPolynomialSurface(proj, disp_array);

    query_map_.create(proj.size(), &getQueue());

    for (int i = 0; i < nn_splits.size(); i++) {
      for (int j = 0; j < disp_vec.size(); j++) {
        query_map_[i * disp_vec.size() + j] = i;
      }
    }

    addProjectedPointNormal(proj,
                            query_map_,
                            mls_result.curvature_,
                            projected_points,
                            projected_points_normals,
                            corresponding_input_indices);

    break;
  }
  case (RANDOM_UNIFORM_DENSITY): {
    // Compute the local point density and add more samples if necessary
    DeviceArray<int> num_points_to_add(
        nn_splits.size(), pcl::oneapi::SHARED_MEMORY, q_);
    int total_points = 0;

    for (int i = 0; i < nn_splits.size(); i++) {
      num_points_to_add[i] = static_cast<int>(
          std::floor(desired_num_points_in_radius_ / 2.0 /
                     static_cast<double>(mls_result.num_neighbors_[i])));
      if (num_points_to_add[i] <= 0)
        total_points++;
      else
        total_points += num_points_to_add[i];
    }

    // Expand all the projection selection to ease projectedpoint buffer calculation
    density_map_.create(total_points, &getQueue());
    query_map_.create(total_points, &getQueue());
    random_u_.create(total_points, &getQueue());
    random_v_.create(total_points, &getQueue());

    for (int i = 0, j = 0; i < nn_splits.size(); i++) {
      if (num_points_to_add[i] <= 0) {
        density_map_[j] = -1;
        query_map_[j] = i;
        j++;
      }
      else {
        for (int num_added = 0; num_added < num_points_to_add[i];) {
          const double u = (*rng_uniform_distribution_)(rng_);
          const double v = (*rng_uniform_distribution_)(rng_);

          // Check if inside circle; if not, try another coin flip
          if (u * u + v * v > search_radius_ * search_radius_ / 4)
            continue;

          random_u_[j] = u;
          random_v_[j] = v;

          density_map_[j] = mls_result.num_neighbors_[i];
          query_map_[j] = i;

          num_added++;
          j++;
        }
      }
    }

    DeviceArray<MLSResult::ProjectionResults> proj;
    mls_result.projectRandomUniformDensity(
        projection_method_, density_map_, query_map_, random_u_, random_v_, proj);
    // need to pass the query_map into below
    addProjectedPointNormal(proj,
                            query_map_,
                            mls_result.curvature_,
                            projected_points,
                            projected_points_normals,
                            corresponding_input_indices);
    break;
  }

  default:
    break;
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::performProcessing(
    PointCloudOut& output)
{
  // Compute the number of coefficients
  nr_coeff_ = (order_ + 1) * (order_ + 2) / 2;

  DeviceArray<int> raw_indices;
  DeviceArray<float> raw_dists;
  DeviceArray<int> raw_splits;

  tree_->setSortedResults(false);

  unsigned int remain_query_size = (*input_).size();
  unsigned int start = 0;
  unsigned int end = 0;

  while (remain_query_size > 0) {
    const int process_size = (remain_query_size / block_size_ > 0)
                                 ? block_size_
                                 : remain_query_size % block_size_;
    end += process_size;

    remain_query_size -= process_size;

    tree_->fixedRadiusSearch(input_, raw_indices, raw_dists, raw_splits, start, end);

    std::vector<int> nn_indices;
    std::vector<int> nn_splits;
    std::vector<int> nn_valid_indices;

    nn_indices.reserve(raw_indices.size());
    nn_splits.reserve(raw_splits.size());
    nn_valid_indices.reserve(raw_splits.size());
    valid_.resize(raw_splits.size());
    nn_indices_remap_.resize(raw_splits.size());

    // Only need indices size >= 3
    int cur_index = 0;
    int split_index = 0;
    for (int i = 0; i < raw_splits.size(); ++i) {
      int num_neighbors;
      num_neighbors = (i < raw_splits.size() - 1) ? raw_splits[i + 1] - raw_splits[i]
                                                  : raw_splits.size() - raw_splits[i];
      nn_indices_remap_.at(i) = split_index;
      if (num_neighbors >= 3) {
        cur_index += num_neighbors;
        nn_splits.emplace_back(cur_index);
        nn_valid_indices.emplace_back(i + start);
        valid_.at(i) = true;
        nn_indices.insert(nn_indices.end(),
                          raw_indices + raw_splits[i],
                          raw_indices + raw_splits[i + 1]);
        split_index++;
      }
      else {
        valid_.at(i) = false;
      }
    }

    PointCloudOut projected_points;
    NormalCloud projected_points_normals;

    if (!nn_indices.empty() && !nn_splits.empty()) {
      computeMLSPointNormal(input_,
                            nn_indices,
                            nn_splits,
                            nn_valid_indices,
                            projected_points,
                            projected_points_normals,
                            *corresponding_input_indices_,
                            mls_results_);

      output.insert(output.end(), projected_points.begin(), projected_points.end());

      if (compute_normals_)
        normals_->insert(normals_->end(),
                         projected_points_normals.begin(),
                         projected_points_normals.end());

      // Perform the distinct-cloud or voxel-grid upsampling
      performUpsampling(output);
    }

    nn_indices_remap_.clear();
    start = end;
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::performUpsampling(
    PointCloudOut& output)
{

  if (upsample_method_ == DISTINCT_CLOUD) {
    typename pcl::PointCloud<PointInT>::Ptr finite_distinct_cloud =
        std::make_shared<pcl::PointCloud<PointInT>>();

    for (std::size_t dp_i = 0; dp_i < distinct_cloud_->size(); ++dp_i) {
      // Distinct cloud may have nan points, skip them
      if (!std::isfinite((*distinct_cloud_)[dp_i].x))
        continue;
      finite_distinct_cloud->points.push_back((*distinct_cloud_)[dp_i]);
    }

    finite_distinct_cloud->width = finite_distinct_cloud->points.size();
    finite_distinct_cloud->height = 1;
    finite_distinct_cloud->is_dense = true;

    std::vector<std::vector<int>> nn_indices;
    std::vector<std::vector<float>> nn_dists;
    // This is using flann kdtree, instead of fixed radius tree
    tree_->setInputCloud(input_);
    tree_->nearestKSearch(finite_distinct_cloud, 1, nn_indices, nn_dists);

    DeviceArray<sycl::float3> finite_distinct_cloud_d(finite_distinct_cloud->width);
    std::vector<int> input_index;
    input_index.reserve(finite_distinct_cloud->width);

    int pt_idx = 0;
    for (auto it = nn_indices.begin(); it != nn_indices.end(); ++it) {
      if (valid_[it->front()] == false)
        continue;

      finite_distinct_cloud_d[pt_idx++] =
          sycl::float3(finite_distinct_cloud->points[it - nn_indices.begin()].x,
                       finite_distinct_cloud->points[it - nn_indices.begin()].y,
                       finite_distinct_cloud->points[it - nn_indices.begin()].z);

      input_index.push_back(nn_indices_remap_.at(it->front()));
    }

    DeviceArray<int> d_input_index(input_index.size());
    d_input_index.upload(input_index);

    DeviceArray<MLSResult::ProjectionResults> proj;
    mls_results_.projectPoint(finite_distinct_cloud_d,
                              d_input_index,
                              projection_method_,
                              5 * nr_coeff_,
                              proj);

    addProjectedPointNormal(proj,
                            d_input_index,
                            mls_results_.curvature_,
                            output,
                            *normals_,
                            *corresponding_input_indices_);
  }

  // For the voxel grid upsampling method, generate the voxel grid and dilate it
  // Then, project the newly obtained points to the MLS surface
  if (upsample_method_ == VOXEL_GRID_DILATION) {
    corresponding_input_indices_ = std::make_shared<PointIndices>();

    // Migrate later as std::map is not efficient in GPU
    MLSVoxelGrid voxel_grid(input_, indices_, voxel_size_, dilation_iteration_num_);
    for (int iteration = 0; iteration < dilation_iteration_num_; ++iteration)
      voxel_grid.dilate();

    typename pcl::PointCloud<PointInT>::Ptr voxel_cloud =
        std::make_shared<pcl::PointCloud<PointInT>>();
    voxel_cloud->width = voxel_grid.voxel_grid_.size();
    voxel_cloud->height = 1;
    voxel_cloud->is_dense = true;
    voxel_cloud->points.resize(voxel_cloud->width * voxel_cloud->height);

    DeviceArray<sycl::float3> voxel_cloud_d(voxel_cloud->width);

    size_t cidx = 0;
    for (auto m_it = voxel_grid.voxel_grid_.begin();
         m_it != voxel_grid.voxel_grid_.end();
         ++m_it) {
      // Get 3D position of point
      Eigen::Vector3f pos;
      voxel_grid.getPosition(m_it->first, pos);

      PointInT p;
      p.x = pos[0];
      p.y = pos[1];
      p.z = pos[2];

      voxel_cloud->points[cidx++] = p;
    }

    std::vector<std::vector<int>> nn_indices;
    std::vector<std::vector<float>> nn_dists;
    // This is using flann kdtree, instead of fixed radius tree
    tree_->setInputCloud(input_);
    tree_->nearestKSearch(voxel_cloud, 1, nn_indices, nn_dists);

    std::vector<int> input_index;
    input_index.reserve(voxel_cloud->width);

    int pt_idx = 0;
    for (auto it = nn_indices.begin(); it != nn_indices.end(); ++it) {
      if (valid_[it->front()] == false)
        continue;

      voxel_cloud_d[pt_idx++] =
          sycl::float3(voxel_cloud->points[it - nn_indices.begin()].x,
                       voxel_cloud->points[it - nn_indices.begin()].y,
                       voxel_cloud->points[it - nn_indices.begin()].z);

      input_index.push_back(nn_indices_remap_.at(it->front()));
    }

    DeviceArray<int> d_input_index(input_index.size());
    d_input_index.upload(input_index);

    DeviceArray<MLSResult::ProjectionResults> proj;
    mls_results_.projectPoint(
        voxel_cloud_d, d_input_index, projection_method_, 5 * nr_coeff_, proj);

    addProjectedPointNormal(proj,
                            d_input_index,
                            mls_results_.curvature_,
                            output,
                            *normals_,
                            *corresponding_input_indices_);
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::copyMissingFields(
    const PointInT& point_in, PointOutT& point_out) const
{
  PointOutT temp = point_out;
  copyPoint(point_in, point_out);
  point_out.x = temp.x;
  point_out.y = temp.y;
  point_out.z = temp.z;
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::addProjectedPointNormal(
    const pcl::oneapi::DeviceArray<MLSResult::ProjectionResults> proj,
    const pcl::oneapi::DeviceArray<int>& query_map,
    const pcl::oneapi::DeviceArray<float>& curvature,
    PointCloudOut& projected_points,
    NormalCloud& projected_points_normals,
    PointIndices& corresponding_input_indices) const
{
  for (int i = 0; i < proj.size(); i++) {
    PointOutT aux;
    int query_idx = (query_map.empty()) ? i : query_map[i];
    aux.x = static_cast<float>(proj[i].point.x());
    aux.y = static_cast<float>(proj[i].point.y());
    aux.z = static_cast<float>(proj[i].point.z());

    // Copy additional point information if available
    copyMissingFields((*input_)[query_idx], aux);

    projected_points.emplace_back(aux);
    corresponding_input_indices.indices.emplace_back(query_idx);

    if (compute_normals_) {
      pcl::Normal aux_normal;
      aux_normal.normal_x = static_cast<float>(proj[i].normal.x());
      aux_normal.normal_y = static_cast<float>(proj[i].normal.y());
      aux_normal.normal_z = static_cast<float>(proj[i].normal.z());
      aux_normal.curvature = curvature[query_idx];
      projected_points_normals.emplace_back(aux_normal);
    }
  }
}

Eigen::MatrixXd
vector_to_eigen_matrix(float* data, int offset, int m, int n)
{
  auto begin = data + offset * m * m;
  auto end = data + offset * m * m + n * m;

  std::vector<float> new_data(begin, end);

  return Eigen::MatrixXf::Map(new_data.data(), m, n).cast<double>();
}

Eigen::VectorXd
vector_to_eigen_vector(float* data, int offset, int m, int n)
{
  auto begin = data + offset * m;
  auto end = data + offset * m + n;

  std::vector<float> new_data(begin, end);

  return Eigen::VectorXf::Map(new_data.data(), n).cast<double>();
}

// void
template <typename PointT>
void
pcl::oneapi::MLSResult::convertQueryBuffer(
    const pcl::oneapi::PointCloudDev<PointT>& cloud,
    const std::vector<int>& query_indices)
{
  query_point_.create(query_indices.size(), q_);
  for (int i = 0; i < query_indices.size(); ++i) {
    query_point_[i].x() = cloud[query_indices.at(i)].x;
    query_point_[i].y() = cloud[query_indices.at(i)].y;
    query_point_[i].z() = cloud[query_indices.at(i)].z;
  }
}

void
pcl::oneapi::MLSResult::projectRandomUniformDensity(
    ProjectionMethod method,
    const DeviceArray<int>& density_map,
    const DeviceArray<int>& query_map,
    const DeviceArray<float>& random_u,
    const DeviceArray<float>& random_v,
    DeviceArray<MLSResult::ProjectionResults>& proj)
{
  proj.create(density_map.size(), q_);

  auto order = order_;
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  const int slmSize = (order + 2) * 2 + nr_coeff;
  const int workitems = proj.size();
  const size_t workitems_aligned = align(workitems, 32);

  // Submit multiple kernels to run simulatenously to handle each case
  // If using single kernel, many branching.  Unknown if single kernel have better
  // performance or multiple

  // handle projectQueryPoint ORTHOGONAL
  if (method == ORTHOGONAL) {
    q_->submit([&](sycl::handler& h) {
      auto query_point_p = query_point_.ptr();
      auto c_vec_p = c_vec_.ptr();
      auto c_vec_map_p = c_vec_map_.ptr();
      auto mean_p = mean_.ptr();
      auto u_axis_p = u_axis_.ptr();
      auto v_axis_p = v_axis_.ptr();
      auto plane_normal_p = plane_normal_.ptr();
      auto query_map_p = query_map.ptr();
      auto density_map_p = density_map.ptr();
      auto proj_p = proj.ptr();
      sycl::local_accessor<float> lDerivativeBuf(sycl::range(slmSize), h);
      sycl::range global{workitems_aligned};
      sycl::range local{1};
      h.parallel_for(sycl::nd_range(global, local), [=](sycl::nd_item<1> it) {
        int idx = it.get_global_linear_id();
        if (idx < workitems) {
          if ((density_map_p[idx] == -1) && (method == ORTHOGONAL)) {
            const int query_idx = query_map_p[idx];
            const int map_idx = c_vec_map_p[query_idx];
            if (map_idx != -1) {
              float u, v, w;

              oneapi::device::getMLSCoordinates(query_point_p[query_idx],
                                                mean_p[query_idx],
                                                u_axis_p[query_idx],
                                                v_axis_p[query_idx],
                                                plane_normal_p[query_idx],
                                                u,
                                                v,
                                                w);

              sycl::local_ptr<float> powBuffer{sycl::local_ptr<float>(lDerivativeBuf)};
              sycl::global_ptr<float> cvecBuffer{sycl::global_ptr<float>(c_vec_p)};

              oneapi::device::projectPointOrthogonalToPolynomialSurface(
                  mean_p[query_idx],
                  u_axis_p[query_idx],
                  v_axis_p[query_idx],
                  plane_normal_p[query_idx],
                  cvecBuffer,
                  powBuffer,
                  it,
                  order,
                  u,
                  v,
                  w,
                  proj_p[idx],
                  map_idx);
            }
            else {
              proj_p[idx].normal = plane_normal_p[query_idx];
              proj_p[idx].point = mean_p[query_idx];
            }
          }
        }
      });
    });
  }
  else {
    // handle projectQuery SIMPLE and NONE
    q_->submit([&](sycl::handler& h) {
      auto mean_p = mean_.ptr();
      auto c_vec_p = c_vec_.ptr();
      auto c_vec_map_p = c_vec_map_.ptr();
      auto plane_normal_p = plane_normal_.ptr();
      auto u_axis_p = u_axis_.ptr();
      auto v_axis_p = v_axis_.ptr();
      auto query_map_p = query_map.ptr();
      auto density_map_p = density_map.ptr();
      auto proj_p = proj.ptr();
      h.parallel_for(workitems, [=](auto& idx) {
        if ((density_map_p[idx] == -1) && (method == SIMPLE)) {
          const int query_idx = query_map_p[idx];
          const int map_idx = c_vec_map_p[query_idx];
          const int nr_coeff = (order + 1) * (order + 2) / 2;
          const int cvec_index = map_idx * nr_coeff;
          if (map_idx != -1) {
            vec3f normal;

            proj_p[idx].point =
                mean_p[query_idx] + (c_vec_p[cvec_index] * plane_normal_p[query_idx]);

            normal = plane_normal_p[query_idx] -
                     c_vec_p[cvec_index + order + 1] * u_axis_p[query_idx] -
                     c_vec_p[cvec_index + 1] * v_axis_p[query_idx];

            normal.normalize();
            proj_p[idx].normal = normal;
          }
          else {
            proj_p[idx].normal = plane_normal_p[query_idx];
            proj_p[idx].point = mean_p[query_idx];
          }
        }
        else if ((density_map_p[idx] == -1) && (method == NONE)) {
          const int query_idx = query_map_p[idx];
          proj_p[idx].normal = plane_normal_p[query_idx];
          proj_p[idx].point = mean_p[query_idx];
        }
      });
    });
  }

  // handle random u and v
  q_->submit([&](sycl::handler& h) {
    auto mean_p = mean_.ptr();
    auto c_vec_p = c_vec_.ptr();
    auto c_vec_map_p = c_vec_map_.ptr();
    auto plane_normal_p = plane_normal_.ptr();
    auto u_axis_p = u_axis_.ptr();
    auto v_axis_p = v_axis_.ptr();
    auto query_map_p = query_map.ptr();
    auto density_map_p = density_map.ptr();
    auto random_u_p = random_u.ptr();
    auto random_v_p = random_v.ptr();
    auto proj_p = proj.ptr();
    sycl::local_accessor<float> lDerivativeBuf(sycl::range(slmSize), h);
    sycl::range global{workitems_aligned};
    sycl::range local{1};
    h.parallel_for(sycl::nd_range(global, local), [=](sycl::nd_item<1> it) {
      const int idx = it.get_global_linear_id();
      if ((idx < workitems) && (density_map_p[idx] != -1)) {
        const int query_idx = query_map_p[idx];
        if (order > 1 && density_map_p[idx] >= 5 * nr_coeff) {
          sycl::local_ptr<float> powBuffer{sycl::local_ptr<float>(lDerivativeBuf)};
          sycl::global_ptr<float> cvecBuffer{sycl::global_ptr<float>(c_vec_p)};
          const int map_idx = c_vec_map_p[query_idx];

          oneapi::device::projectPointSimpleToPolynomialSurface(
              mean_p[query_idx],
              u_axis_p[query_idx],
              v_axis_p[query_idx],
              plane_normal_p[query_idx],
              cvecBuffer,
              powBuffer,
              it,
              order,
              map_idx,
              random_u_p[idx],
              random_v_p[idx],
              proj_p[idx]);
        }
        else {
          oneapi::device::projectPointToMLSPlane(mean_p[query_idx],
                                                 u_axis_p[query_idx],
                                                 v_axis_p[query_idx],
                                                 plane_normal_p[query_idx],
                                                 random_u_p[idx],
                                                 random_v_p[idx],
                                                 proj_p[idx]);
        }
      }
    });
  });

  q_->wait();
}

void
pcl::oneapi::MLSResult::projectPointSimpleToPolynomialSurface(
    DeviceArray<MLSResult::ProjectionResults>& proj,
    const DeviceArray<MLSResult::Displacement>& disp)
{
  const int order = order_;
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  const int slmSize = (order + 2) * 2 + nr_coeff;
  const int disp_size = disp.size();
  const int workitems = query_count_;
  const size_t workitems_aligned = align(workitems, 32);

  proj.create(workitems * disp_size, q_);

  q_->submit([&](sycl::handler& h) {
      auto c_vec_p = c_vec_.ptr();
      auto c_vec_map_p = c_vec_map_.ptr();
      auto mean_p = mean_.ptr();
      auto u_axis_p = u_axis_.ptr();
      auto v_axis_p = v_axis_.ptr();
      auto disp_p = disp.ptr();
      auto plane_normal_p = plane_normal_.ptr();
      auto proj_p = proj.ptr();
      sycl::local_accessor<float> lDerivativeBuf(sycl::range(slmSize), h);
      sycl::range global{workitems_aligned};
      sycl::range local{1};
      h.parallel_for(sycl::nd_range(global, local), [=](sycl::nd_item<1> it) {
        const int idx = it.get_global_linear_id();
        if (idx < workitems) {
          const int map_idx = c_vec_map_p[idx];

          sycl::local_ptr<float> powBuffer{sycl::local_ptr<float>(lDerivativeBuf)};
          sycl::global_ptr<float> cvecBuffer{sycl::global_ptr<float>(c_vec_p)};

          for (int i = 0; i < disp_size; i++) {
            oneapi::device::projectPointSimpleToPolynomialSurface(
                mean_p[idx],
                u_axis_p[idx],
                v_axis_p[idx],
                plane_normal_p[idx],
                cvecBuffer,
                powBuffer,
                it,
                order,
                map_idx,
                disp_p[i].u,
                disp_p[i].v,
                proj_p[idx * disp_size + i]);
          }
        }
      });
    }).wait();
}

template <typename PointT>
inline void
pcl::oneapi::MLSResult::projectPoint(const DeviceArray<PointT>& point,
                                     const DeviceArray<int>& query_map,
                                     const ProjectionMethod method,
                                     int required_neighbors,
                                     DeviceArray<ProjectionResults>& proj)
{
  auto order = order_;
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  const int slmSize = (order + 2) * 2 + nr_coeff;
  const size_t work_items = query_map.size();
  const size_t work_items_aligned = align(work_items, 32);

  proj.create(work_items, q_);
  q_->submit([&](sycl::handler& h) {
      auto point_p = point.ptr();
      auto c_vec_p = c_vec_.ptr();
      auto c_vec_map_p = c_vec_map_.ptr();
      auto mean_p = mean_.ptr();
      auto u_axis_p = u_axis_.ptr();
      auto v_axis_p = v_axis_.ptr();
      auto plane_normal_p = plane_normal_.ptr();
      auto query_map_p = query_map.ptr();
      auto num_neighbors_p = num_neighbors_.ptr();
      auto proj_p = proj.ptr();
      sycl::local_accessor<float> lDerivativeBuf(sycl::range(slmSize), h);
      sycl::range global{work_items_aligned};
      sycl::range local{1};
      h.parallel_for(sycl::nd_range(global, local), [=](sycl::nd_item<1> it) {
        int idx = it.get_global_linear_id();
        if (idx < work_items) {
          const int query_idx = query_map_p[idx];
          const int cvec_map_idx = c_vec_map_p[query_idx];
          const int cvec_idx = cvec_map_idx * nr_coeff;

          float u, v, w;

          oneapi::device::getMLSCoordinates(point_p[idx],
                                            mean_p[query_idx],
                                            u_axis_p[query_idx],
                                            v_axis_p[query_idx],
                                            plane_normal_p[query_idx],
                                            u,
                                            v,
                                            w);

          if (order > 1 && num_neighbors_p[query_idx] >= required_neighbors &&
              std::isfinite(c_vec_p[cvec_idx]) && (method != NONE)) {
            sycl::local_ptr<float> powBuffer{sycl::local_ptr<float>(lDerivativeBuf)};
            sycl::global_ptr<float> cvecBuffer{sycl::global_ptr<float>(c_vec_p)};
            if (method == ORTHOGONAL)
              oneapi::device::projectPointOrthogonalToPolynomialSurface(
                  mean_p[query_idx],
                  u_axis_p[query_idx],
                  v_axis_p[query_idx],
                  plane_normal_p[query_idx],
                  cvecBuffer,
                  powBuffer,
                  it,
                  order,
                  u,
                  v,
                  w,
                  proj_p[idx],
                  cvec_map_idx);
            else
              oneapi::device::projectPointSimpleToPolynomialSurface(
                  mean_p[query_idx],
                  u_axis_p[query_idx],
                  v_axis_p[query_idx],
                  plane_normal_p[query_idx],
                  cvecBuffer,
                  powBuffer,
                  it,
                  order,
                  cvec_map_idx,
                  u,
                  v,
                  proj_p[idx]);
          }
          else {
            oneapi::device::projectPointToMLSPlane(mean_p[query_idx],
                                                   u_axis_p[query_idx],
                                                   v_axis_p[query_idx],
                                                   plane_normal_p[query_idx],
                                                   u,
                                                   v,
                                                   proj_p[idx]);
          }
        }
      });
    }).wait();
}

void
pcl::oneapi::MLSResult::projectQueryPoint(
    ProjectionMethod method, DeviceArray<MLSResult::ProjectionResults>& proj)
{
  int order = order_;
  proj.create(query_count_, q_);

  const int nr_coeff = (order + 1) * (order + 2) / 2;

  if (method != NONE) {
    if (method == ORTHOGONAL) {
      const int slmSize = (order + 2) * 2 + nr_coeff;
      const int workitems = mean_.size();
      const size_t workitems_aligned = align(workitems, 32);

      q_->submit([&](sycl::handler& h) {
        auto query_pt_p = query_point_.ptr();
        auto c_vec_p = c_vec_.ptr();
        auto c_vec_map_p = c_vec_map_.ptr();
        auto mean_p = mean_.ptr();
        auto u_axis_p = u_axis_.ptr();
        auto v_axis_p = v_axis_.ptr();
        auto plane_normal_p = plane_normal_.ptr();
        auto proj_p = proj.ptr();
        sycl::local_accessor<float> lDerivativeBuf(sycl::range(slmSize), h);
        sycl::range global{workitems_aligned};
        sycl::range local{1};
        h.parallel_for(sycl::nd_range(global, local), [=](sycl::nd_item<1> it) {
          int idx = it.get_global_linear_id();
          if (idx < workitems) {
            const int map_idx = c_vec_map_p[idx];
            const int cvec_index = map_idx * nr_coeff;

            if ((map_idx != -1) && (sycl::isfinite(c_vec_p[cvec_index]))) {
              float u, v, w;
              oneapi::device::getMLSCoordinates(query_pt_p[idx],
                                                mean_p[idx],
                                                u_axis_p[idx],
                                                v_axis_p[idx],
                                                plane_normal_p[idx],
                                                u,
                                                v,
                                                w);

              sycl::local_ptr<float> powBuffer{sycl::local_ptr<float>(lDerivativeBuf)};
              sycl::global_ptr<float> cvecBuffer{sycl::global_ptr<float>(c_vec_p)};

              oneapi::device::projectPointOrthogonalToPolynomialSurface(
                  mean_p[idx],
                  u_axis_p[idx],
                  v_axis_p[idx],
                  plane_normal_p[idx],
                  cvecBuffer,
                  powBuffer,
                  it,
                  order,
                  u,
                  v,
                  w,
                  proj_p[idx],
                  map_idx);
            }
            else {
              proj_p[idx].normal = plane_normal_p[idx];
              proj_p[idx].point = mean_p[idx];
            }
          }
        });
      });
    }
    else // SIMPLE
    {
      q_->submit([&](sycl::handler& h) {
        auto mean_p = mean_.ptr();
        auto c_vec_p = c_vec_.ptr();
        auto c_vec_map_p = c_vec_map_.ptr();
        auto plane_normal_p = plane_normal_.ptr();
        auto u_axis_p = u_axis_.ptr();
        auto v_axis_p = v_axis_.ptr();
        auto proj_p = proj.ptr();
        h.parallel_for(mean_.size(), [=](auto& idx) {
          const int map_idx = c_vec_map_p[idx];
          const int nr_coeff = (order + 1) * (order + 2) / 2;
          const int cvec_index = map_idx * nr_coeff;
          if ((map_idx != -1) && (sycl::isfinite(c_vec_p[cvec_index]))) {
            vec3f normal;
            proj_p[idx].point =
                mean_p[idx] + (c_vec_p[cvec_index] * plane_normal_p[idx]);

            normal = plane_normal_p[idx] -
                     c_vec_p[cvec_index + order + 1] * u_axis_p[idx] -
                     c_vec_p[cvec_index + 1] * v_axis_p[idx];

            normal.normalize();
            proj_p[idx].normal = normal;
          }
          else {
            proj_p[idx].normal = plane_normal_p[idx];
            proj_p[idx].point = mean_p[idx];
          }
        });
      });
    }

    q_->wait();
  }
  else // NONE
  {
    proj.create(query_count_, q_);
    for (int i = 0; i < mean_.size(); i++) {
      proj[i].normal = plane_normal_[i];
      proj[i].point = mean_[i];
      proj[i].u = 0;
      proj[i].v = 0;
    }
  }
}

template <typename PointT>
void
pcl::oneapi::MLSResult::computeMLSSurface(
    const pcl::oneapi::PointCloudDev<PointT>& cloud,
    const std::vector<int>& nn_indices,
    const std::vector<int>& nn_splits,
    double search_radius,
    const int polynomial_order)
{
  nn_indices_.upload(nn_indices.data(), nn_indices.size());
  nn_splits_.upload(nn_splits.data(), nn_splits.size());

  query_count_ = nn_splits_.size();

  // Compute Model Coefficients
  /////////////////////////////
  mean_.create(query_count_, q_);
  u_axis_.create(query_count_, pcl::oneapi::DEVICE_MEMORY, q_);
  v_axis_.create(query_count_, pcl::oneapi::DEVICE_MEMORY, q_);
  plane_normal_.create(query_count_, q_);
  curvature_.create(query_count_, q_);

  q_->submit([&](sycl::handler& h) {
    auto cloud_p = cloud.points.ptr();
    auto indices_p = nn_indices_.ptr();
    auto query_p = query_point_.ptr();
    auto segments_p = nn_splits_.ptr();
    auto plane_normal_p = plane_normal_.ptr();
    auto curvature_p = curvature_.ptr();
    auto mean_p = mean_.ptr();
    auto u_axis_p = u_axis_.ptr();
    auto v_axis_p = v_axis_.ptr();
    h.parallel_for(nn_splits.size(), [=](auto& idx) {
      const int start = (idx == 0) ? 0 : segments_p[idx - 1];
      const int end = segments_p[idx];

      sycl::float3 centroid;
      oneapi::device::compute3DCentroid(cloud_p, indices_p, start, end, centroid);

      matrix3x3f covariance;
      oneapi::device::computeCovarianceMatrix(
          cloud_p, indices_p, start, end, centroid, covariance);

      sycl::float3 eigen_vector;
      float eigen_value;

      oneapi::device::eigen33(covariance, eigen_value, eigen_vector);

      vec4f coefficients(eigen_vector, 0.0f);
      vec4f centroid4(centroid, 0.0f);

      coefficients.data.w() = -1 * coefficients.dot(centroid4);

      vec3f query_point(query_p[idx]);

      if (!sycl::isfinite(eigen_vector.x()) || !sycl::isfinite(eigen_vector.y()) ||
          !sycl::isfinite(eigen_vector.z())) {
        // Invalid plane coefficients, this may happen if the input cloud is non-dense
        // (it contains invalid points). Keep the input point and stop here.
        mean_p[idx] = query_point;
        return;
      }

      // Projected query point
      vec3f coefficients3(coefficients.x(), coefficients.y(), coefficients.z());

      const float distance = query_point.dot(coefficients3) + coefficients.w();

      sycl::float3 meanvalue = query_point.data - distance * coefficients3.data;

      // Sum the diagonal
      float curvature = covariance.trace3x3();

      // Compute the curvature surface change
      if (curvature != 0)
        curvature = sycl::fabs(eigen_value / curvature);

      // Local coordinate system (Darboux frame)
      vec3f v = coefficients3.unitOrthogonal();
      vec3f u = coefficients3.cross(v);

      plane_normal_p[idx] = coefficients3;
      v_axis_p[idx] = v;
      u_axis_p[idx] = u;
      mean_p[idx] = meanvalue;
      curvature_p[idx] = curvature;
    });
  });

  num_neighbors_.create(nn_splits.size(), q_);

  for (int i = 0; i < nn_splits.size(); i++) {
    int start = (i == 0) ? 0 : nn_splits.at(i - 1);
    int end = nn_splits.at(i);

    num_neighbors_[i] = end - start;
  }

  // Perform polynomial fit to update point and normal
  ////////////////////////////////////////////////////

  order_ = polynomial_order;
  const int order = order_;
  const int nr_coeff = (order_ + 1) * (order_ + 2) / 2;
  const float radius_sqr = (float)(search_radius * search_radius);

  const size_t local_size = nr_coeff;
  const size_t localitems_aligned = align(local_size, 4);
  const size_t workitems_aligned = nn_splits.size() * localitems_aligned;

  struct p_order_map {
    int ui;
    int vi;
  };

  std::vector<struct p_order_map> order_map(nr_coeff);
  int p = 0;

  for (int ui = 0; ui <= order; ++ui) {
    for (int vi = 0; vi <= order - ui; ++vi) {
      order_map[p++] = {ui, vi};
    }
  }

  sycl::buffer order_map_d(order_map);

  P_weight_Pt_.create(nn_splits.size() * nr_coeff * nr_coeff, q_);
  DeviceArray<float> d_c_vec(nn_splits.size() * nr_coeff);

  q_->wait();

  if (q_->get_device().is_gpu()) {
    // Compare to CPU version, the neighbors are sorted.  The nn_indices_ are not sorted
    // The output doesn't need the nn_indices_to be sorted
    q_->submit([&](sycl::handler& h) {
      auto cloud_p = cloud.points.ptr();
      auto indices_p = nn_indices_.ptr();
      auto segments_p = nn_splits_.ptr();
      auto plane_normal_p = plane_normal_.ptr();
      auto mean_p = mean_.ptr();
      auto u_axis_p = u_axis_.ptr();
      auto v_axis_p = v_axis_.ptr();
      auto p_weight_pt_p = P_weight_Pt_.ptr();
      auto c_vec_p = d_c_vec.ptr();
      sycl::range global{workitems_aligned, local_size};
      sycl::range local{localitems_aligned, local_size};
      // Store the P and P weight
      sycl::local_accessor<float, 2> shareBuf(
          sycl::range<2>{localitems_aligned * 3, local_size}, h);
      sycl::accessor<struct p_order_map,
                     1,
                     sycl::access::mode::read,
                     sycl::access::target::device>
          order_map_p(order_map_d, h);
      h.parallel_for(sycl::nd_range<2>(global, local), [=](sycl::nd_item<2> it) {
        const int l_x = it.get_local_id(0);
        const int l_y = it.get_local_id(1);
        const int g_x = it.get_global_id(0);

        int idx = g_x / localitems_aligned;

        const size_t start = (idx == 0) ? 0 : segments_p[idx - 1];
        const size_t end = segments_p[idx];
        const size_t neighbors = end - start;

        size_t block = 0;
        if (neighbors >= local_size)
          block = divUp(neighbors, local_size);

        float weight_pt = 0.0f;
        float cvec = 0.0f;

        sycl::float3 mean = mean_p[idx];
        sycl::float3 u = u_axis_p[idx];
        sycl::float3 v = v_axis_p[idx];
        sycl::float3 plane_normal = plane_normal_p[idx];

        for (int i = 0; i < block; i++) {
          if (l_x < local_size) {
            if (i * local_size + l_x < neighbors) {
              sycl::float3 cloud =
                  sycl::float3(cloud_p[indices_p[start + i * local_size + l_x]].x,
                               cloud_p[indices_p[start + i * local_size + l_x]].y,
                               cloud_p[indices_p[start + i * local_size + l_x]].z);
              sycl::float3 de_meaned = cloud - mean;
              float weight_vec =
                  sycl::exp(-1 * sycl::dot(de_meaned, de_meaned) / radius_sqr);

              // Go through neighbors, transform them in the local coordinate system,
              // save height and the evaluation of the polynomial's terms
              float u_coord = sycl::dot(de_meaned, u);
              float v_coord = sycl::dot(de_meaned, v);

              float f_vec = sycl::dot(de_meaned, plane_normal);

              float u_pow = 1.0f;
              float v_pow = 1.0f;

              for (int m = 0; m < order_map_p[l_y].ui; ++m) {
                u_pow *= u_coord;
              }

              for (int m = 0; m < order_map_p[l_y].vi; ++m) {
                v_pow *= v_coord;
              }

              float p = u_pow * v_pow;

              // Copy the P to local memory

              // P_weight =  P * weight_vec.diagonal
              shareBuf[l_y][l_x] = p;
              shareBuf[l_y + local_size][l_x] = p * weight_vec;
              shareBuf[l_y + local_size * 2][l_x] = p * weight_vec * f_vec;
            }
            else {
              shareBuf[l_y + local_size * 2][l_x] = 0.0f;
              shareBuf[l_y + local_size][l_x] = 0.0f;
            }
          }

          sycl::group_barrier(it.get_group());

          if (l_x < local_size) {
            for (int ni = 0; ni < local_size; ni++) {
              weight_pt += shareBuf[l_y + local_size][ni] * shareBuf[l_x][ni];
            }

            for (int ni = 0; ni < local_size; ni++) {
              cvec += shareBuf[l_y + local_size * 2][ni];
            }
          }
          sycl::group_barrier(it.get_group());
        }

        if (l_x < local_size) {
          p_weight_pt_p[idx * local_size * local_size + l_x * local_size + l_y] =
              weight_pt;
          if (l_x == 0)
            c_vec_p[idx * local_size + l_y] = cvec;
        }
      });
    });

    c_vec_.create(nn_splits.size() * nr_coeff, q_);
    c_vec_map_.create(nn_splits.size(), q_);

    q_->wait();

#pragma omp parallel for
    for (int s = 0; s < nn_splits.size(); ++s) {

      auto neighbors = num_neighbors_[s];

      if (neighbors >= nr_coeff) {

        Eigen::MatrixXd P_weight_Pt =
            vector_to_eigen_matrix(P_weight_Pt_.ptr(), s, nr_coeff, nr_coeff);
        Eigen::VectorXd c_vec =
            vector_to_eigen_vector(d_c_vec.ptr(), s, nr_coeff, nr_coeff);

        P_weight_Pt.llt().solveInPlace(c_vec);

        std::vector<float> c_vec_out(c_vec.data(),
                                     c_vec.data() + c_vec.rows() * c_vec.cols());

        if (std::isfinite(c_vec_out[0])) {
          for (int ii = 0; ii < nr_coeff; ii++) {
            c_vec_[s * nr_coeff + ii] = c_vec_out.at(ii);
          }
          c_vec_map_[s] = s;
        }
        else {
          c_vec_map_[s] = -1;
        }
      }
      else {
        c_vec_map_[s] = -1;
      }
    }
  }
  else {
    c_vec_.create(nn_splits.size() * nr_coeff, q_);
    c_vec_map_.create(nn_splits.size(), q_);

#pragma omp parallel for
    for (int idx = 0; idx < nn_splits.size(); ++idx) {
      Eigen::VectorXd c_vec;
      const size_t start = (idx == 0) ? 0 : nn_splits_.ptr()[idx - 1];
      const size_t end = nn_splits_.ptr()[idx];
      const size_t num_neighbors = end - start;

      if (num_neighbors >= nr_coeff) {
        Eigen::VectorXd weight_vec(num_neighbors);
        Eigen::VectorXd f_vec(num_neighbors);
        Eigen::MatrixXd P(nr_coeff, num_neighbors);
        Eigen::MatrixXd P_weight_Pt(nr_coeff, nr_coeff);

        std::vector<Eigen::Vector3d, Eigen::aligned_allocator<Eigen::Vector3d>>
            de_meaned(num_neighbors);

        for (std::size_t ni = 0; ni < static_cast<std::size_t>(num_neighbors); ++ni) {
          de_meaned[ni][0] = cloud.points.ptr()[nn_indices_.ptr()[start + ni]].x -
                             mean_.ptr()[idx].x();
          de_meaned[ni][1] = cloud.points.ptr()[nn_indices_.ptr()[start + ni]].y -
                             mean_.ptr()[idx].y();
          de_meaned[ni][2] = cloud.points.ptr()[nn_indices_.ptr()[start + ni]].z -
                             mean_.ptr()[idx].z();

          weight_vec(ni) = std::exp(-(de_meaned[ni].dot(de_meaned[ni])) / radius_sqr);
        }

        Eigen::Vector3d u_axis(
            u_axis_.ptr()[idx].x(), u_axis_.ptr()[idx].y(), u_axis_.ptr()[idx].z());
        Eigen::Vector3d v_axis(
            v_axis_.ptr()[idx].x(), v_axis_.ptr()[idx].y(), v_axis_.ptr()[idx].z());
        Eigen::Vector3d plane_normal(plane_normal_.ptr()[idx].x(),
                                     plane_normal_.ptr()[idx].y(),
                                     plane_normal_.ptr()[idx].z());

        for (std::size_t ni = 0; ni < static_cast<std::size_t>(num_neighbors); ++ni) {
          // Transforming coordinates
          const double u_coord = de_meaned[ni].dot(u_axis);
          const double v_coord = de_meaned[ni].dot(v_axis);
          f_vec(ni) = de_meaned[ni].dot(plane_normal);

          // Compute the polynomial's terms at the current point
          int j = 0;
          double u_pow = 1;
          for (int ui = 0; ui <= order; ++ui) {
            double v_pow = 1;
            for (int vi = 0; vi <= order - ui; ++vi) {
              P(j++, ni) = u_pow * v_pow;
              v_pow *= v_coord;
            }
            u_pow *= u_coord;
          }
        }

        // Computing coefficients
        const Eigen::MatrixXd P_weight = P * weight_vec.asDiagonal();
        P_weight_Pt = P_weight * P.transpose();
        c_vec = P_weight * f_vec;
        P_weight_Pt.llt().solveInPlace(c_vec);

        std::vector<float> c_vec_out(c_vec.data(),
                                     c_vec.data() + c_vec.rows() * c_vec.cols());

        if (std::isfinite(c_vec_out[0])) {
          for (int ii = 0; ii < nr_coeff; ii++) {
            c_vec_[idx * nr_coeff + ii] = c_vec_out.at(ii);
          }
          c_vec_map_[idx] = idx;
        }
        else {
          c_vec_map_[idx] = -1;
        }
      }
      else {
        c_vec_map_[idx] = -1;
      }
    } // for idx
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::MLSVoxelGrid::MLSVoxelGrid(
    PointCloudDevInConstPtr& cloud,
    IndicesDevPtr& indices,
    float voxel_size,
    int dilation_iteration_num)
: voxel_grid_(), data_size_(), voxel_size_(voxel_size)
{
  getMinMax3D(*cloud, *indices, bounding_min_, bounding_max_);
  bounding_min_ -=
      Eigen::Vector4f::Constant(voxel_size_ * (dilation_iteration_num + 1));
  bounding_max_ +=
      Eigen::Vector4f::Constant(voxel_size_ * (dilation_iteration_num + 1));

  Eigen::Vector4f bounding_box_size = bounding_max_ - bounding_min_;
  const double max_size =
      (std::max)((std::max)(bounding_box_size.x(), bounding_box_size.y()),
                 bounding_box_size.z());
  // Put initial cloud in voxel grid
  data_size_ = static_cast<std::uint64_t>(std::ceil(max_size / voxel_size_));
  for (std::size_t i = 0; i < indices->size(); ++i)
    if (std::isfinite((*cloud)[(*indices)[i]].x)) {
      Eigen::Vector3i pos;
      getCellIndex((*cloud)[(*indices)[i]].getVector3fMap(), pos);

      uint64_t index_1d;
      getIndexIn1D(pos, index_1d);
      Leaf leaf;
      voxel_grid_[index_1d] = leaf;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::MLSVoxelGrid::dilate()
{
  HashMap new_voxel_grid = voxel_grid_;
  for (auto m_it = voxel_grid_.begin(); m_it != voxel_grid_.end(); ++m_it) {
    Eigen::Vector3i index;
    getIndexIn3D(m_it->first, index);

    // Now dilate all of its voxels
    for (int x = -1; x <= 1; ++x)
      for (int y = -1; y <= 1; ++y)
        for (int z = -1; z <= 1; ++z)
          if (x != 0 || y != 0 || z != 0) {
            Eigen::Vector3i new_index;
            new_index = index + Eigen::Vector3i(x, y, z);

            std::uint64_t index_1d;
            getIndexIn1D(new_index, index_1d);
            Leaf leaf;
            new_voxel_grid[index_1d] = leaf;
          }
  }
  voxel_grid_ = new_voxel_grid;
}

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::MovingLeastSquares<PointInT, PointOutT>::setSearchRadius(double radius)
{
  search_radius_ = radius;
  sqr_gauss_param_ = search_radius_ * search_radius_;

  if (tree_) {
    tree_->setInputCloud(input_, search_radius_);
  }
}

#define PCL_INSTANTIATE_MovingLeastSquares(T, OutT)                                    \
  template class PCL_EXPORTS pcl::oneapi::MovingLeastSquares<T, OutT>;

#endif // PCL_ONEAPI_SURFACE_IMPL_MLS_HPP_
