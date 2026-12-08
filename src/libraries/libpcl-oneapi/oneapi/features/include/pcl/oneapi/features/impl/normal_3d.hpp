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

#ifndef PCL_ONEAPI_FEATURES_IMPL_NORMAL_3D_H_
#define PCL_ONEAPI_FEATURES_IMPL_NORMAL_3D_H_

#include <pcl/oneapi/common/device/centroid.h>
#include <pcl/oneapi/common/device/eigen.h>
#include <pcl/oneapi/features/normal_3d.h>
#include <pcl/oneapi/utils/common.h>

namespace pcl {
namespace oneapi {
namespace device {

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
struct NormalEstimator {
  enum {
    LOG_WARP_SIZE = 4,
    WARP_SIZE = 1 << LOG_WARP_SIZE,
    STRIDE = WARP_SIZE,
    CTA_SIZE = 128,
    WARPS = CTA_SIZE / WARP_SIZE,
    MIN_NEIGHBOORS = 3
  };

  const int* splits_ptr;
  const int* indices_ptr;
  const PointInT* input_ptr;
  PointOutT* plane_ptr;
  std::size_t total_items;
  int* check_nan_ptr;

  inline void
  computePointNormalGPUKernel(sycl::nd_item<2>& it) const
  {
    sycl::sub_group sg = it.get_sub_group();
    int sg_idx = sg.get_local_id()[0];
    int gidx = it.get_local_linear_id() >> LOG_WARP_SIZE;

    int idx = it.get_group_linear_id() * WARPS + gidx;

    if (idx >= total_items)
      return;

    int size = splits_ptr[idx + 1] - splits_ptr[idx];

    if ((size < MIN_NEIGHBOORS) && (sg_idx == 0)) {
      constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
      plane_ptr[idx].normal[0] = NaN;
      plane_ptr[idx].normal[1] = NaN;
      plane_ptr[idx].normal[2] = NaN;
      plane_ptr[idx].curvature = NaN;
      sycl::atomic_ref<int,
                       sycl::memory_order::relaxed,
                       sycl::memory_scope::system,
                       sycl::access::address_space::global_space>(*check_nan_ptr) += 1;
      return;
    }

    const int* ibeg = &indices_ptr[splits_ptr[idx]];
    const int* iend = ibeg + size;

    // compute covariance matrix
    float dxx = 0.0f;
    float dxy = 0.0f;
    float dxz = 0.0f;
    float dyy = 0.0f;
    float dyz = 0.0f;
    float dzz = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    float dz = 0.0f;

    PointInT first_pt = input_ptr[*ibeg];

    /*
    if ((sg_idx == 0) && (idx == 0))
    {
      int startidx = splits_ptr[idx];
      sycl::ext::oneapi::experimental::printf("indices is %d %d %d %d\n",
          indices_ptr[startidx], indices_ptr[startidx+1],
          indices_ptr[startidx+2], indices_ptr[startidx+3]);

      sycl::ext::oneapi::experimental::printf("first point = (%f %f %f), size=%d\n",
          first_pt.x, first_pt.y, first_pt.z, size);
    }
    */

    for (const int* t = ibeg + sg_idx; t < iend; t += STRIDE) {
      PointInT p = input_ptr[*t];
      PointInT d = p;

      d.x = p.x - first_pt.x;
      d.y = p.y - first_pt.y;
      d.z = p.z - first_pt.z;

      dxx += d.x * d.x;
      dxy += d.x * d.y;
      dxz += d.x * d.z;
      dyy += d.y * d.y;
      dyz += d.y * d.z;
      dzz += d.z * d.z;
      dx += d.x;
      dy += d.y;
      dz += d.z;
    }

    dxx = sycl::reduce_over_group(sg, dxx, std::plus<>());
    dxy = sycl::reduce_over_group(sg, dxy, std::plus<>());
    dxz = sycl::reduce_over_group(sg, dxz, std::plus<>());
    dyy = sycl::reduce_over_group(sg, dyy, std::plus<>());
    dyz = sycl::reduce_over_group(sg, dyz, std::plus<>());
    dzz = sycl::reduce_over_group(sg, dzz, std::plus<>());
    dx = sycl::reduce_over_group(sg, dx, std::plus<>());
    dy = sycl::reduce_over_group(sg, dy, std::plus<>());
    dz = sycl::reduce_over_group(sg, dz, std::plus<>());

    // solvePlaneParameters
    if (sg_idx == 0) {
      dxx *= 1.f / size;
      dxy *= 1.f / size;
      dxz *= 1.f / size;
      dyy *= 1.f / size;
      dyz *= 1.f / size;
      dzz *= 1.f / size;
      dx *= 1.f / size;
      dy *= 1.f / size;
      dz *= 1.f / size;

      matrix3x3f covariance;
      covariance[0].x() = dxx - dx * dx;
      covariance[0].y() = dxy - dx * dy;
      covariance[0].z() = dxz - dx * dz;
      covariance[1].y() = dyy - dy * dy;
      covariance[1].z() = dyz - dy * dz;
      covariance[2].z() = dzz - dz * dz;
      covariance[1].x() = covariance[0].y();
      covariance[2].x() = covariance[0].z();
      covariance[2].y() = covariance[1].z();

      sycl::float3 eigen_vector;
      float eigen_value;

      oneapi::device::eigen33(covariance, eigen_value, eigen_vector);

      // Compute the curvature surface change
      float eig_sum = covariance[0].x() + covariance[1].y() + covariance[2].z();
      float curvature = (eig_sum == 0) ? 0 : sycl::fabs(eigen_value / eig_sum);

      plane_ptr[idx].normal[0] = eigen_vector.x();
      plane_ptr[idx].normal[1] = eigen_vector.y();
      plane_ptr[idx].normal[2] = eigen_vector.z();
      plane_ptr[idx].curvature = curvature;
    }
  }

  inline void
  computePointNormalCPUKernel(int idx) const
  {
    const int start = splits_ptr[idx];
    const int end = splits_ptr[idx + 1];

    sycl::float3 centroid;
    oneapi::device::compute3DCentroid(input_ptr, indices_ptr, start, end, centroid);

    matrix3x3f covariance;
    oneapi::device::computeCovarianceMatrix(
        input_ptr, indices_ptr, start, end, centroid, covariance);

    sycl::float3 eigen_vector;
    float eigen_value;

    oneapi::device::eigen33(covariance, eigen_value, eigen_vector);

    // Compute the curvature surface change
    float eig_sum = covariance[0].x() + covariance[1].y() + covariance[2].z();
    float curvature = (eig_sum == 0) ? 0 : sycl::fabs(eigen_value / eig_sum);

    plane_ptr[idx].normal[0] = eigen_vector.x();
    plane_ptr[idx].normal[1] = eigen_vector.y();
    plane_ptr[idx].normal[2] = eigen_vector.z();
    plane_ptr[idx].curvature = curvature;
  }
};

//////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
struct FlipNormal {
  const PointInT* input_ptr;
  sycl::float3 vp;
  std::size_t total_items;
  PointOutT* normal_ptr;

  inline void
  flipNormalTowardsViewpointKernel(sycl::nd_item<2>& it) const
  {
    int idx = it.get_global_linear_id();

    if (idx < total_items) {
      sycl::float3 n = sycl::float3(normal_ptr[idx].normal[0],
                                    normal_ptr[idx].normal[1],
                                    normal_ptr[idx].normal[2]);

      float vp_x = vp.x() - input_ptr[idx].x;
      float vp_y = vp.y() - input_ptr[idx].y;
      float vp_z = vp.z() - input_ptr[idx].z;

      // Dot product between the (viewpoint - point) and the plane normal
      float cos_theta = vp_x * n.x() + vp_y * n.y() + vp_z * n.z();

      if ((cos_theta < 0) &&
          (!sycl::isnan(n.x()) && !sycl::isnan(n.y()) && !sycl::isnan(n.z()))) {
        n.x() *= -1;
        n.y() *= -1;
        n.z() *= -1;

        normal_ptr[idx].normal[0] = n.x();
        normal_ptr[idx].normal[1] = n.y();
        normal_ptr[idx].normal[2] = n.z();
      }
      else if (!sycl::isfinite(n.x()) || !sycl::isfinite(n.y()) ||
               !sycl::isfinite(n.z())) {
        constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
        normal_ptr[idx].normal[0] = NaN;
        normal_ptr[idx].normal[1] = NaN;
        normal_ptr[idx].normal[2] = NaN;
      }
    }
  }
};

} // namespace device

template <typename PointInT, typename PointOutT>
void
flipNormalTowardsViewpoint(
    const typename pcl::oneapi::PointCloudDev<PointInT>::ConstPtr& cloud,
    const float vpx,
    const float vpy,
    const float vpz,
    pcl::oneapi::PointCloudDev<PointOutT>& normals,
    sycl::queue& queue)
{
  int block = 64;
  int grid = divUp(normals.size(), block);

  pcl::oneapi::device::FlipNormal<PointInT, PointOutT> flip;
  flip.input_ptr = cloud->points.ptr();
  flip.vp = sycl::float3(vpx, vpy, vpz);
  flip.total_items = normals.size();
  flip.normal_ptr = normals.points.ptr();

  queue
      .submit([&](sycl::handler& cgh) {
        cgh.parallel_for(
            sycl::nd_range<2>(sycl::range<2>(1, grid) * sycl::range<2>(1, block),
                              sycl::range<2>(1, block)),
            [=](sycl::nd_item<2> it) { flip.flipNormalTowardsViewpointKernel(it); });
      })
      .wait();
}

template <typename PointInT, typename PointOutT>
void
flipNormalTowardsNormalsMean(
    const typename pcl::oneapi::PointCloudDev<PointInT>::ConstPtr& cloud,
    pcl::oneapi::PointCloudDev<PointOutT>& normals)
{
  (void)cloud;
  (void)normals;

  /* TODO:
  Eigen::Vector3f normal_mean = Eigen::Vector3f::Zero ();

  for (const auto &normal_index : normal_indices)
  {
    const PointNT& cur_pt = normal_cloud[normal_index];

    if (pcl::isFinite (cur_pt))
    {
      normal_mean += cur_pt.getNormalVector3fMap ();
    }
  }

  if (normal_mean.isZero ())
    return false;

  normal_mean.normalize ();

  if (normal.dot (normal_mean) < 0)
  {
    normal = -normal;
  }
  */
}

} // namespace oneapi
} // namespace pcl

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::NormalEstimation<PointInT, PointOutT>::computeFeature(
    PointCloudOut& output)
{
  PointCloudDevOut normals;

  computeFeature(normals);

  normals.download(output);
}

///////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT, typename PointOutT>
void
pcl::oneapi::NormalEstimation<PointInT, PointOutT>::computeFeature(
    PointCloudDevOut& output)
{
  pcl::oneapi::DeviceArray<int> nn_indices;
  pcl::oneapi::DeviceArray<float> nn_dists;
  pcl::oneapi::DeviceArray<int> nn_splits;

  // FIXME remove normals below, just use output
  PointCloudDevOut normals(input_->size(), &getQueue());

  output.is_dense = true;

  // Save a few cycles by not checking every point for NaN/Inf values if the cloud is
  // set to dense
  if (this->searchForNeighbors(
          input_, search_parameter_, nn_indices, nn_dists, nn_splits) != 0) {
    if (computePointNormal(surface_, nn_indices, nn_splits, normals) != true) {
      output.is_dense = false;
    }

    pcl::oneapi::flipNormalTowardsViewpoint<PointInT>(
        input_, vpx_, vpy_, vpz_, normals, getQueue());
  }

  output = normals;
}

template <typename PointInT, typename PointOutT>
bool
pcl::oneapi::NormalEstimation<PointInT, PointOutT>::computePointNormal(
    const PointCloudDevConstPtr& cloud,
    const pcl::oneapi::DeviceArray<int>& indices,
    const pcl::oneapi::DeviceArray<int>& splits,
    PointCloudDevOut& normals)
{
  auto& queue = getQueue();
  pcl::oneapi::DeviceArray<int> check_nan(1, &queue);
  check_nan[0] = 0;
  bool status = true;

  using NE = pcl::oneapi::device::NormalEstimator<PointInT, PointOutT>;
  pcl::oneapi::device::NormalEstimator<PointInT, PointOutT> est;
  est.total_items = normals.size();
  est.splits_ptr = splits.ptr();
  est.indices_ptr = indices.ptr();
  est.input_ptr = cloud->points.ptr();
  est.plane_ptr = normals.points.ptr();
  est.check_nan_ptr = check_nan.ptr();

  int block = NE::CTA_SIZE;
  int grid = divUp(est.total_items, NE::WARPS);

  if (queue.get_device().is_gpu()) {
    queue
        .submit([&](sycl::handler& cgh) {
          cgh.parallel_for(
              sycl::nd_range<2>(sycl::range<2>(1, grid) * sycl::range<2>(1, block),
                                sycl::range<2>(1, block)),
              [=](sycl::nd_item<2> it) [[sycl::reqd_sub_group_size(NE::WARP_SIZE)]] {
                est.computePointNormalGPUKernel(it);
              });
        })
        .wait();
  }
  else {
    queue
        .submit([&](sycl::handler& cgh) {
          cgh.parallel_for(est.total_items,
                           [=](auto& idx) { est.computePointNormalCPUKernel(idx); });
        })
        .wait();
  }

  if (*est.check_nan_ptr > 0)
    status = false;

  return status;
}

#define PCL_INSTANTIATE_NormalEstimation(T, NT)                                        \
  template class PCL_EXPORTS pcl::oneapi::NormalEstimation<T, NT>;

#endif // PCL_ONEAPI_FEATURES_IMPL_NORMAL_3D_H_
