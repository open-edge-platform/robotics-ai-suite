/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: MIT                            *
 *                                                         *
 * Derived from NanoGICP / DLIO (VECTR Lab, UCLA)          *
 * and fast_gicp (Kenji Koide)                             *
 *                                                         *
 * Intel oneAPI / SYCL Accelerated NanoGICP for DLIO       *
 *                                                         *
 ***********************************************************/

#pragma once

#include <Eigen/Core>
#include <Eigen/Geometry>
#include <sycl/sycl.hpp>

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/registration/registration.h>

#include "nano_gicp/lsq_registration.h"
#include "nano_gicp/nano_gicp.h"

namespace nano_gicp
{
namespace oneapi
{

template <typename PointSource, typename PointTarget>
class NanoGICPOneAPI : public LsqRegistration<PointSource, PointTarget>
{
public:
  using Scalar = float;
  using Matrix4 = typename pcl::Registration<PointSource, PointTarget, Scalar>::Matrix4;

  using PointCloudSource =
    typename pcl::Registration<PointSource, PointTarget, Scalar>::PointCloudSource;
  using PointCloudSourcePtr = typename PointCloudSource::Ptr;
  using PointCloudSourceConstPtr = typename PointCloudSource::ConstPtr;

  using PointCloudTarget =
    typename pcl::Registration<PointSource, PointTarget, Scalar>::PointCloudTarget;
  using PointCloudTargetPtr = typename PointCloudTarget::Ptr;
  using PointCloudTargetConstPtr = typename PointCloudTarget::ConstPtr;

  using KdTreeOneAPI = pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>;
  using KdTreeOneAPIPtr = typename KdTreeOneAPI::Ptr;
  using KdTreeOneAPIConstPtr = typename KdTreeOneAPI::ConstPtr;

protected:
  using pcl::Registration<PointSource, PointTarget, Scalar>::reg_name_;
  using pcl::Registration<PointSource, PointTarget, Scalar>::input_;
  using pcl::Registration<PointSource, PointTarget, Scalar>::target_;
  using pcl::Registration<PointSource, PointTarget, Scalar>::final_transformation_;
  using pcl::Registration<PointSource, PointTarget, Scalar>::nr_iterations_;
  using pcl::Registration<PointSource, PointTarget, Scalar>::converged_;
  using LsqRegistration<PointSource, PointTarget>::max_iterations_;

public:
  NanoGICPOneAPI();
  virtual ~NanoGICPOneAPI() override;

  void setQueue(sycl::queue & queue);
  sycl::queue & getQueue() const;

  void setNumThreads(int n);
  void setCorrespondenceRandomness(int k);
  void setMaxCorrespondenceDistance(double corr);
  void setRegularizationMethod(RegularizationMethod method);

  virtual void swapSourceAndTarget() override;
  virtual void clearSource() override;
  virtual void clearTarget() override;

  virtual void setInputSource(const PointCloudSourceConstPtr & cloud) override;
  void setInputSourceDevice(
    const pcl::oneapi::PointCloudDev<pcl::PointXYZ> & dev_cloud,
    const sycl::event & dep = sycl::event{});
  void setSourceCovariances(const std::shared_ptr<const CovarianceList> & covs);
  virtual void setInputTarget(const PointCloudTargetConstPtr & cloud) override;
  void setTargetCovariances(const std::shared_ptr<const CovarianceList> & covs);

  virtual void registerInputSource(const PointCloudSourceConstPtr & cloud);
  virtual void registerInputTarget(const PointCloudTargetConstPtr & cloud);

  virtual bool calculateSourceCovariances();
  bool calculateSourceCovariancesDevice();
  virtual bool calculateTargetCovariances();

  void alignDeviceOnly(const Matrix4 & guess = Matrix4::Identity());

  std::shared_ptr<const CovarianceList> getSourceCovariances() const;
  std::shared_ptr<const CovarianceList> getTargetCovariances() const { return target_covs_; }

  virtual void update_correspondences(const Eigen::Isometry3d & trans);

protected:
  sycl::event update_correspondences_async(const Eigen::Isometry3d & trans);

  virtual void computeTransformation(PointCloudSource & output, const Matrix4 & guess) override;

  virtual double linearize(
    const Eigen::Isometry3d & trans, Eigen::Matrix<double, 6, 6> * H,
    Eigen::Matrix<double, 6, 1> * b) override;

  virtual double compute_error(const Eigen::Isometry3d & trans) override;

  template <typename PointT>
  bool calculate_covariances_oneapi(
    const typename pcl::PointCloud<PointT>::ConstPtr & cloud, KdTreeOneAPI & kdtree,
    pcl::oneapi::DeviceArray<sycl::float4> & d_pts_out, bool & pts_dev_synced,
    pcl::oneapi::DeviceArray<float> & d_covs_out, CovarianceList & covariances, float & density);

  bool calculate_covariances_device_only(
    std::size_t n, KdTreeOneAPI & kdtree, const pcl::oneapi::DeviceArray<sycl::float4> & d_pts,
    pcl::oneapi::DeviceArray<float> & d_covs_out, float & density);

  void downloadCovariancesFromDevice(
    const pcl::oneapi::DeviceArray<float> & d_covs, std::size_t n,
    CovarianceList & covariances) const;

  void syncSourceDeviceBuffers();
  void syncTargetDeviceBuffers();

public:
  KdTreeOneAPIPtr source_kdtree_;
  KdTreeOneAPIPtr target_kdtree_;

  pcl::PointCloud<pcl::PointXYZ>::Ptr source_xyz_;
  pcl::PointCloud<pcl::PointXYZ>::Ptr target_xyz_;

  mutable std::shared_ptr<const CovarianceList> source_covs_;
  std::shared_ptr<const CovarianceList> target_covs_;

  float source_density_{0.0f};
  float target_density_{0.0f};
  int num_correspondences{0};

protected:
  sycl::queue * queue_{nullptr};
  int num_threads_{4};
  int k_correspondences_{20};
  double corr_dist_threshold_{std::numeric_limits<float>::max()};
  RegularizationMethod regularization_method_{RegularizationMethod::PLANE};
  std::size_t source_num_points_{0};

  // Device USM buffers for fast SYCL correspondence, Mahalanobis, and Jacobian evaluation
  pcl::oneapi::DeviceArray<sycl::float4> d_source_pts_;
  pcl::oneapi::DeviceArray<sycl::float4> d_target_pts_;
  pcl::oneapi::DeviceArray<float> d_source_covs_;  // 9 floats (3x3) per source point
  pcl::oneapi::DeviceArray<float> d_target_covs_;  // 9 floats (3x3) per target point
  pcl::oneapi::DeviceArray<int> d_correspondences_;
  pcl::oneapi::DeviceArray<float> d_mahalanobis_;  // 9 floats (3x3) per source point

  // Reusable device buffers to avoid per-iteration USM allocations
  pcl::oneapi::DeviceArray<float> d_query_flat_;
  pcl::oneapi::DeviceArray<int> d_nn_indices_;
  pcl::oneapi::DeviceArray<float> d_nn_sq_dists_;
  double * d_accum_usm_{nullptr};
  float * d_density_usm_{nullptr};

  bool source_pts_dev_synced_{false};
  bool target_pts_dev_synced_{false};
  bool source_dev_synced_{false};
  bool target_dev_synced_{false};
  const void * synced_source_cov_ptr_{nullptr};
  const void * synced_target_cov_ptr_{nullptr};
};

}  // namespace oneapi
}  // namespace nano_gicp
