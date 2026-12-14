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

#include "dlio/dlio.h"
#include "nano_gicp/oneapi/nano_gicp_oneapi.h"

#ifdef _OPENMP
#include <omp.h>
#endif

namespace nano_gicp
{
namespace oneapi
{

namespace
{

constexpr std::size_t kReductionWgSize = 256;
constexpr std::size_t kMaxReductionGroups = 64;
constexpr int kLinearizeTerms = 28;

inline sycl::float3 getLargest3x3VectorDevice(
  const sycl::float3 m0, const sycl::float3 m1, const sycl::float3 m2)
{
  sycl::float3 cp0 = sycl::cross(m0, m1);
  sycl::float3 cp1 = sycl::cross(m0, m2);
  sycl::float3 cp2 = sycl::cross(m1, m2);

  float l0 = sycl::length(cp0);
  float l1 = sycl::length(cp1);
  float l2 = sycl::length(cp2);

  float max_l = sycl::fmax(sycl::fmax(l0, l1), l2);
  if (max_l <= 1e-12f) {
    return sycl::float3(0.0f, 0.0f, 1.0f);
  }
  if (max_l == l0) return cp0 / max_l;
  if (max_l == l1) return cp1 / max_l;
  return cp2 / max_l;
}

inline void computeRoots2Device(float b, float c, sycl::float3 & roots)
{
  roots.x() = 0.0f;
  float d = sycl::fmax(0.0f, b * b - 4.0f * c);
  float sd = sycl::sqrt(d);
  roots.z() = 0.5f * (b + sd);
  roots.y() = 0.5f * (b - sd);
}

inline void computeRoots3Device(
  const sycl::float3 m0, const sycl::float3 m1, const sycl::float3 m2, sycl::float3 & roots)
{
  float c0 = m0.x() * m1.y() * m2.z() + 2.0f * m0.y() * m0.z() * m1.z() - m0.x() * m1.z() * m1.z() -
             m1.y() * m0.z() * m0.z() - m2.z() * m0.y() * m0.y();
  float c1 = m0.x() * m1.y() - m0.y() * m0.y() + m0.x() * m2.z() - m0.z() * m0.z() +
             m1.y() * m2.z() - m1.z() * m1.z();
  float c2 = m0.x() + m1.y() + m2.z();

  if (sycl::fabs(c0) < std::numeric_limits<float>::epsilon()) {
    computeRoots2Device(c2, c1, roots);
  } else {
    constexpr float s_inv3 = 1.0f / 3.0f;
    const float s_sqrt3 = sycl::sqrt(3.0f);
    float c2_over_3 = c2 * s_inv3;
    float a_over_3 = sycl::fmin(0.0f, (c1 - c2 * c2_over_3) * s_inv3);
    float half_b = 0.5f * (c0 + c2_over_3 * (2.0f * c2_over_3 * c2_over_3 - c1));
    float q = sycl::fmin(0.0f, half_b * half_b + a_over_3 * a_over_3 * a_over_3);

    float rho = sycl::sqrt(-a_over_3);
    float theta = sycl::atan2(sycl::sqrt(-q), half_b) * s_inv3;
    float cos_theta = sycl::cos(theta);
    float sin_theta = sycl::sin(theta);

    roots.x() = c2_over_3 + 2.0f * rho * cos_theta;
    roots.y() = c2_over_3 - rho * (cos_theta + s_sqrt3 * sin_theta);
    roots.z() = c2_over_3 - rho * (cos_theta - s_sqrt3 * sin_theta);

    if (roots.x() >= roots.y()) std::swap(roots.x(), roots.y());
    if (roots.y() >= roots.z()) {
      std::swap(roots.y(), roots.z());
      if (roots.x() >= roots.y()) std::swap(roots.x(), roots.y());
    }
    if (roots.x() <= 0.0f) {
      computeRoots2Device(c2, c1, roots);
    }
  }
}

inline sycl::float3 smallestEigenvector3x3Device(
  float c00, float c01, float c02, float c11, float c12, float c22)
{
  sycl::float3 r0(c00, c01, c02);
  sycl::float3 r1(c01, c11, c12);
  sycl::float3 r2(c02, c12, c22);

  sycl::float3 scale_tmp = sycl::fmax(sycl::fmax(sycl::fabs(r0), sycl::fabs(r1)), sycl::fabs(r2));
  float scale = sycl::fmax(sycl::fmax(scale_tmp.x(), scale_tmp.y()), scale_tmp.z());
  if (scale <= std::numeric_limits<float>::min()) {
    scale = 1.0f;
  }

  r0 /= scale;
  r1 /= scale;
  r2 /= scale;

  sycl::float3 eig_vals;
  computeRoots3Device(r0, r1, r2, eig_vals);

  r0.x() -= eig_vals.x();
  r1.y() -= eig_vals.x();
  r2.z() -= eig_vals.x();
  return getLargest3x3VectorDevice(r0, r1, r2);
}

template <typename PointT>
void uploadCloudAsFloat4(
  const typename pcl::PointCloud<PointT>::ConstPtr & cloud, sycl::queue & q,
  pcl::oneapi::DeviceArray<sycl::float4> & d_pts)
{
  const std::size_t n = cloud ? cloud->size() : 0;
  if (n == 0) {
    d_pts.release();
    return;
  }
  std::vector<sycl::float4> host_pts(n);
  for (std::size_t i = 0; i < n; ++i) {
    host_pts[i] = sycl::float4((*cloud)[i].x, (*cloud)[i].y, (*cloud)[i].z, 1.0f);
  }
  if (d_pts.size() != n) {
    d_pts.create(n, &q);
  }
  d_pts.upload(host_pts.data(), n);
}

// Closed-form 3x3 symmetric positive-definite matrix inverse on SYCL device
inline void invert3x3Sym(const float m[9], float inv_out[9])
{
  float a00 = m[0], a01 = m[1], a02 = m[2];
  float a10 = m[3], a11 = m[4], a12 = m[5];
  float a20 = m[6], a21 = m[7], a22 = m[8];

  float c00 = a11 * a22 - a12 * a21;
  float c01 = -(a10 * a22 - a12 * a20);
  float c02 = a10 * a21 - a11 * a20;

  float c10 = -(a01 * a22 - a02 * a21);
  float c11 = a00 * a22 - a02 * a20;
  float c12 = -(a00 * a21 - a01 * a20);

  float c20 = a01 * a12 - a02 * a11;
  float c21 = -(a00 * a12 - a02 * a10);
  float c22 = a00 * a11 - a01 * a10;

  float det = a00 * c00 + a01 * c01 + a02 * c02;
  float inv_det = (sycl::fabs(det) > 1e-12f) ? (1.0f / det) : 0.0f;

  inv_out[0] = c00 * inv_det;
  inv_out[1] = c10 * inv_det;
  inv_out[2] = c20 * inv_det;
  inv_out[3] = c01 * inv_det;
  inv_out[4] = c11 * inv_det;
  inv_out[5] = c21 * inv_det;
  inv_out[6] = c02 * inv_det;
  inv_out[7] = c12 * inv_det;
  inv_out[8] = c22 * inv_det;
}

// Compute regularized 3x3 plane covariance from symmetric 3x3 scatter matrix on SYCL device
inline void regularizeCovariance3x3Device(
  float c00, float c01, float c02, float c11, float c12, float c22, RegularizationMethod method,
  float out9[9])
{
  if (method == RegularizationMethod::NONE) {
    out9[0] = c00;
    out9[1] = c01;
    out9[2] = c02;
    out9[3] = c01;
    out9[4] = c11;
    out9[5] = c12;
    out9[6] = c02;
    out9[7] = c12;
    out9[8] = c22;
    return;
  }

  sycl::float3 normal = smallestEigenvector3x3Device(c00, c01, c02, c11, c12, c22);

  float n_len = sycl::length(normal);
  if (n_len > 1e-6f && sycl::isfinite(n_len)) {
    normal /= n_len;
  } else {
    normal = sycl::float3(0.0f, 0.0f, 1.0f);
  }

  // For PLANE regularization: C_reg = I - (1 - eps) * n * n^T where eps = 1e-3
  constexpr float eps = 1e-3f;
  constexpr float alpha = 1.0f - eps;

  out9[0] = 1.0f - alpha * normal.x() * normal.x();
  out9[1] = -alpha * normal.x() * normal.y();
  out9[2] = -alpha * normal.x() * normal.z();
  out9[3] = out9[1];
  out9[4] = 1.0f - alpha * normal.y() * normal.y();
  out9[5] = -alpha * normal.y() * normal.z();
  out9[6] = out9[2];
  out9[7] = out9[5];
  out9[8] = 1.0f - alpha * normal.z() * normal.z();
}

}  // namespace

template <typename PointSource, typename PointTarget>
NanoGICPOneAPI<PointSource, PointTarget>::NanoGICPOneAPI()
{
#ifdef _OPENMP
  num_threads_ = omp_get_max_threads();
#else
  num_threads_ = 1;
#endif
  k_correspondences_ = 20;
  reg_name_ = "NanoGICPOneAPI";
  corr_dist_threshold_ = std::numeric_limits<float>::max();
  regularization_method_ = RegularizationMethod::PLANE;
}

template <typename PointSource, typename PointTarget>
NanoGICPOneAPI<PointSource, PointTarget>::~NanoGICPOneAPI()
{
  if (d_accum_usm_ && queue_) {
    sycl::free(d_accum_usm_, *queue_);
    d_accum_usm_ = nullptr;
  }
  if (d_density_usm_ && queue_) {
    sycl::free(d_density_usm_, *queue_);
    d_density_usm_ = nullptr;
  }
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setQueue(sycl::queue & queue)
{
  if (queue_ != &queue) {
    if (d_accum_usm_ && queue_) {
      sycl::free(d_accum_usm_, *queue_);
      d_accum_usm_ = nullptr;
    }
    if (d_density_usm_ && queue_) {
      sycl::free(d_density_usm_, *queue_);
      d_density_usm_ = nullptr;
    }
    d_source_pts_.release();
    d_target_pts_.release();
    d_source_covs_.release();
    d_target_covs_.release();
    d_correspondences_.release();
    d_mahalanobis_.release();
    d_query_flat_.release();
    d_nn_indices_.release();
    d_nn_sq_dists_.release();
    source_pts_dev_synced_ = false;
    target_pts_dev_synced_ = false;
    source_dev_synced_ = false;
    target_dev_synced_ = false;
    queue_ = &queue;
    d_accum_usm_ = sycl::malloc_shared<double>(kMaxReductionGroups * kLinearizeTerms, *queue_);
    d_density_usm_ = sycl::malloc_shared<float>(kMaxReductionGroups, *queue_);
  }
}

template <typename PointSource, typename PointTarget>
sycl::queue & NanoGICPOneAPI<PointSource, PointTarget>::getQueue() const
{
  return queue_ ? *queue_ : pcl::oneapi::getDefaultQueue();
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setNumThreads(int n)
{
  num_threads_ = n;
#ifdef _OPENMP
  if (n == 0) {
    num_threads_ = omp_get_max_threads();
  }
#endif
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setCorrespondenceRandomness(int k)
{
  k_correspondences_ = k;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setMaxCorrespondenceDistance(double corr)
{
  corr_dist_threshold_ = corr;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setRegularizationMethod(RegularizationMethod method)
{
  regularization_method_ = method;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::swapSourceAndTarget()
{
  input_.swap(target_);
  source_kdtree_.swap(target_kdtree_);
  source_xyz_.swap(target_xyz_);
  source_covs_.swap(target_covs_);
  d_source_pts_.swap(d_target_pts_);
  d_source_covs_.swap(d_target_covs_);
  std::swap(source_pts_dev_synced_, target_pts_dev_synced_);
  std::swap(source_dev_synced_, target_dev_synced_);
  std::swap(synced_source_cov_ptr_, synced_target_cov_ptr_);
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::clearSource()
{
  input_.reset();
  source_xyz_.reset();
  source_covs_.reset();
  source_num_points_ = 0;
  source_pts_dev_synced_ = false;
  source_dev_synced_ = false;
  synced_source_cov_ptr_ = nullptr;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::clearTarget()
{
  target_.reset();
  target_xyz_.reset();
  target_covs_.reset();
  target_pts_dev_synced_ = false;
  target_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::registerInputSource(
  const PointCloudSourceConstPtr & cloud)
{
  if (input_ == cloud) {
    return;
  }
  pcl::Registration<PointSource, PointTarget, Scalar>::setInputSource(cloud);
  source_xyz_.reset();
  source_num_points_ = cloud ? cloud->size() : 0;
  source_pts_dev_synced_ = false;
  source_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::registerInputTarget(
  const PointCloudTargetConstPtr & cloud)
{
  if (target_ == cloud) {
    return;
  }
  pcl::Registration<PointSource, PointTarget, Scalar>::setInputTarget(cloud);
  target_xyz_.reset();
  target_pts_dev_synced_ = false;
  target_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setInputSource(
  const PointCloudSourceConstPtr & cloud)
{
  if (input_ == cloud) {
    return;
  }
  pcl::Registration<PointSource, PointTarget, Scalar>::setInputSource(cloud);
  source_xyz_.reset();
  source_num_points_ = cloud ? cloud->size() : 0;

  sycl::queue & q = getQueue();
  uploadCloudAsFloat4<PointSource>(cloud, q, d_source_pts_);
  source_pts_dev_synced_ = (source_num_points_ > 0);

  source_kdtree_ = pcl::make_shared<KdTreeOneAPI>(false);
  source_kdtree_->setQueue(q);
  if (source_num_points_ > 0) {
    source_kdtree_->setInputCloud(
      reinterpret_cast<const float *>(d_source_pts_.ptr()), source_num_points_,
      sizeof(sycl::float4));
  }

  source_covs_.reset();
  source_dev_synced_ = false;
  synced_source_cov_ptr_ = nullptr;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setInputSourceDevice(
  const pcl::oneapi::PointCloudDev<pcl::PointXYZ> & dev_cloud, const sycl::event & dep)
{
  static_assert(
    sizeof(pcl::PointXYZ) == sizeof(sycl::float4),
    "pcl::PointXYZ must match sycl::float4 layout (16 bytes)");
  input_.reset();
  source_xyz_.reset();
  source_num_points_ = dev_cloud.size();
  source_covs_.reset();
  source_dev_synced_ = false;
  synced_source_cov_ptr_ = nullptr;

  sycl::queue & q = getQueue();
  if (source_num_points_ == 0) {
    source_pts_dev_synced_ = false;
    source_kdtree_.reset();
    return;
  }

  if (d_source_pts_.size() < source_num_points_) {
    d_source_pts_.create(source_num_points_, &q);
  }
  q.memcpy(
     d_source_pts_.ptr(), dev_cloud.points.ptr(), source_num_points_ * sizeof(sycl::float4), dep)
    .wait_and_throw();
  source_pts_dev_synced_ = true;

  source_kdtree_ = pcl::make_shared<KdTreeOneAPI>(false);
  source_kdtree_->setQueue(q);
  source_kdtree_->setInputCloud(
    reinterpret_cast<const float *>(d_source_pts_.ptr()), source_num_points_, sizeof(sycl::float4));
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setInputTarget(
  const PointCloudTargetConstPtr & cloud)
{
  if (target_ == cloud) {
    return;
  }
  pcl::Registration<PointSource, PointTarget, Scalar>::setInputTarget(cloud);
  target_xyz_.reset();

  sycl::queue & q = getQueue();
  uploadCloudAsFloat4<PointTarget>(cloud, q, d_target_pts_);
  target_pts_dev_synced_ = (cloud && !cloud->empty());

  target_kdtree_ = pcl::make_shared<KdTreeOneAPI>(false);
  target_kdtree_->setQueue(q);
  if (cloud && !cloud->empty()) {
    target_kdtree_->setInputCloud(
      reinterpret_cast<const float *>(d_target_pts_.ptr()), cloud->size(), sizeof(sycl::float4));
  }

  target_covs_.reset();
  target_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setSourceCovariances(
  const std::shared_ptr<const CovarianceList> & covs)
{
  source_covs_ = covs;
  source_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::setTargetCovariances(
  const std::shared_ptr<const CovarianceList> & covs)
{
  target_covs_ = covs;
  target_dev_synced_ = false;
}

template <typename PointSource, typename PointTarget>
bool NanoGICPOneAPI<PointSource, PointTarget>::calculateSourceCovariances()
{
  if (!input_ || !source_kdtree_) {
    return false;
  }
  auto source_covs = std::make_shared<CovarianceList>();
  float density = 0.0f;
  bool ret = calculate_covariances_oneapi<PointSource>(
    input_, *source_kdtree_, d_source_pts_, source_pts_dev_synced_, d_source_covs_, *source_covs,
    density);
  source_covs_ = source_covs;
  source_density_ = density;
  synced_source_cov_ptr_ = source_covs_.get();
  source_dev_synced_ = true;
  return ret;
}

template <typename PointSource, typename PointTarget>
bool NanoGICPOneAPI<PointSource, PointTarget>::calculateSourceCovariancesDevice()
{
  if (source_num_points_ == 0 || !source_pts_dev_synced_ || !source_kdtree_) {
    return false;
  }
  float density = 0.0f;
  bool ret = calculate_covariances_device_only(
    source_num_points_, *source_kdtree_, d_source_pts_, d_source_covs_, density);
  source_covs_.reset();
  source_density_ = density;
  synced_source_cov_ptr_ = nullptr;
  source_dev_synced_ = ret;
  return ret;
}

template <typename PointSource, typename PointTarget>
std::shared_ptr<const CovarianceList>
NanoGICPOneAPI<PointSource, PointTarget>::getSourceCovariances() const
{
  if (!source_covs_ && source_dev_synced_ && source_num_points_ > 0) {
    auto covs = std::make_shared<CovarianceList>();
    downloadCovariancesFromDevice(d_source_covs_, source_num_points_, *covs);
    source_covs_ = covs;
  }
  return source_covs_;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::alignDeviceOnly(const Matrix4 & guess)
{
  if (source_num_points_ == 0 || !target_ || target_->empty()) {
    converged_ = false;
    final_transformation_ = guess;
    return;
  }
  if (!source_dev_synced_) {
    calculateSourceCovariancesDevice();
  }
  if (target_covs_ == nullptr || target_covs_->size() != target_->size()) {
    calculateTargetCovariances();
  }

  syncSourceDeviceBuffers();
  syncTargetDeviceBuffers();

  Eigen::Isometry3d x0 = Eigen::Isometry3d(guess.template cast<double>());
  this->lm_lambda_ = -1.0;
  converged_ = false;
  nr_iterations_ = 0;

  for (int i = 0; i < max_iterations_ && !converged_; ++i) {
    nr_iterations_ = i + 1;
    Eigen::Isometry3d delta;
    if (!this->step_optimize(x0, delta)) {
      break;
    }
    converged_ = this->is_converged(delta);
  }
  final_transformation_ = x0.cast<float>().matrix();
}

template <typename PointSource, typename PointTarget>
bool NanoGICPOneAPI<PointSource, PointTarget>::calculateTargetCovariances()
{
  if (!target_ || !target_kdtree_) {
    return false;
  }
  auto target_covs = std::make_shared<CovarianceList>();
  float density = 0.0f;
  bool ret = calculate_covariances_oneapi<PointTarget>(
    target_, *target_kdtree_, d_target_pts_, target_pts_dev_synced_, d_target_covs_, *target_covs,
    density);
  target_covs_ = target_covs;
  target_density_ = density;
  synced_target_cov_ptr_ = target_covs_.get();
  target_dev_synced_ = true;
  return ret;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::syncSourceDeviceBuffers()
{
  const std::size_t n = input_ ? input_->size() : source_num_points_;
  sycl::queue & q = getQueue();

  if (!source_pts_dev_synced_ || d_source_pts_.size() < n) {
    uploadCloudAsFloat4<PointSource>(input_, q, d_source_pts_);
    source_pts_dev_synced_ = true;
  }

  if (
    source_dev_synced_ && d_source_covs_.size() >= n * 9 &&
    (synced_source_cov_ptr_ == source_covs_.get() || source_covs_ == nullptr)) {
    return;
  }

  std::vector<float> host_covs(n * 9);
  for (std::size_t i = 0; i < n; ++i) {
    const auto & C = (*source_covs_)[i];
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        host_covs[i * 9 + r * 3 + c] = static_cast<float>(C(r, c));
      }
    }
  }

  if (d_source_covs_.size() < n * 9) {
    d_source_covs_.create(n * 9, &q);
  }
  d_source_covs_.upload(host_covs.data(), n * 9);

  synced_source_cov_ptr_ = source_covs_.get();
  source_dev_synced_ = true;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::syncTargetDeviceBuffers()
{
  const std::size_t m = target_->size();
  sycl::queue & q = getQueue();

  if (!target_pts_dev_synced_ || d_target_pts_.size() != m) {
    uploadCloudAsFloat4<PointTarget>(target_, q, d_target_pts_);
    target_pts_dev_synced_ = true;
  }

  if (
    target_dev_synced_ && synced_target_cov_ptr_ == target_covs_.get() &&
    d_target_covs_.size() == m * 9) {
    return;
  }

  std::vector<float> host_covs(m * 9);
  for (std::size_t i = 0; i < m; ++i) {
    const auto & C = (*target_covs_)[i];
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) {
        host_covs[i * 9 + r * 3 + c] = static_cast<float>(C(r, c));
      }
    }
  }

  if (d_target_covs_.size() != m * 9) {
    d_target_covs_.create(m * 9, &q);
  }
  d_target_covs_.upload(host_covs.data(), m * 9);

  synced_target_cov_ptr_ = target_covs_.get();
  target_dev_synced_ = true;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::computeTransformation(
  PointCloudSource & output, const Matrix4 & guess)
{
  if (source_covs_ == nullptr || source_covs_->size() != input_->size()) {
    calculateSourceCovariances();
  }
  if (target_covs_ == nullptr || target_covs_->size() != target_->size()) {
    calculateTargetCovariances();
  }

  syncSourceDeviceBuffers();
  syncTargetDeviceBuffers();

  LsqRegistration<PointSource, PointTarget>::computeTransformation(output, guess);
}

template <typename PointSource, typename PointTarget>
sycl::event NanoGICPOneAPI<PointSource, PointTarget>::update_correspondences_async(
  const Eigen::Isometry3d & trans)
{
  sycl::queue & q = getQueue();
  const std::size_t n = input_ ? input_->size() : source_num_points_;

  syncSourceDeviceBuffers();
  syncTargetDeviceBuffers();

  Eigen::Matrix4f trans_f = trans.matrix().cast<float>();

  const float r00 = trans_f(0, 0), r01 = trans_f(0, 1), r02 = trans_f(0, 2), tx = trans_f(0, 3);
  const float r10 = trans_f(1, 0), r11 = trans_f(1, 1), r12 = trans_f(1, 2), ty = trans_f(1, 3);
  const float r20 = trans_f(2, 0), r21 = trans_f(2, 1), r22 = trans_f(2, 2), tz = trans_f(2, 3);

  // 1. Transform source points directly on-device into reusable packed query buffer
  if (d_query_flat_.size() < n * 3) {
    d_query_flat_.create(n * 3, &q);
  }
  const sycl::float4 * src_pts_ptr = d_source_pts_.ptr();
  float * query_ptr = d_query_flat_.ptr();

  sycl::event ev_tf = q.submit([&](sycl::handler & h) {
    h.parallel_for(sycl::range<1>(n), [=](sycl::id<1> item) {
      const std::size_t i = item[0];
      const sycl::float4 p = src_pts_ptr[i];
      float * out = query_ptr + i * 3;
      out[0] = r00 * p.x() + r01 * p.y() + r02 * p.z() + tx;
      out[1] = r10 * p.x() + r11 * p.y() + r12 * p.z() + ty;
      out[2] = r20 * p.x() + r21 * p.y() + r22 * p.z() + tz;
    });
  });

  // 2. Zero-copy async batch 1-NN search on GPU via pcl::oneapi::KdTreeFLANN::nearestKSearchAsync
  sycl::event ev_knn = target_kdtree_->nearestKSearchAsync(
    d_query_flat_.ptr(), n, 1, d_nn_indices_, d_nn_sq_dists_, 0, {ev_tf});

  // 3. SYCL kernel: filter correspondences by max distance & compute 3x3 Mahalanobis inverse
  if (d_correspondences_.size() < n) {
    d_correspondences_.create(n, &q);
  }
  if (d_mahalanobis_.size() < n * 9) {
    d_mahalanobis_.create(n * 9, &q);
  }

  const int * idx_ptr = d_nn_indices_.ptr();
  const float * dist_ptr = d_nn_sq_dists_.ptr();
  const float * src_cov_ptr = d_source_covs_.ptr();
  const float * tgt_cov_ptr = d_target_covs_.ptr();
  int * corr_ptr = d_correspondences_.ptr();
  float * maha_ptr = d_mahalanobis_.ptr();
  const float max_sq_dist = static_cast<float>(corr_dist_threshold_ * corr_dist_threshold_);
  const int target_size = static_cast<int>(target_->size());

  // Chain directly on ev_knn without host wait; linearize() depends on the returned event
  return q.submit([&](sycl::handler & h) {
    h.depends_on(ev_knn);
    h.parallel_for(sycl::range<1>(n), [=](sycl::id<1> item) {
      const std::size_t i = item[0];
      const int tgt_idx = idx_ptr[i];
      const float sq_d = dist_ptr[i];

      if (tgt_idx < 0 || tgt_idx >= target_size || sq_d >= max_sq_dist) {
        corr_ptr[i] = -1;
        return;
      }
      corr_ptr[i] = tgt_idx;

      const float * cA = src_cov_ptr + i * 9;
      const float * cB = tgt_cov_ptr + static_cast<std::size_t>(tgt_idx) * 9;

      // Compute R * cov_A
      float rc00 = r00 * cA[0] + r01 * cA[3] + r02 * cA[6];
      float rc01 = r00 * cA[1] + r01 * cA[4] + r02 * cA[7];
      float rc02 = r00 * cA[2] + r01 * cA[5] + r02 * cA[8];

      float rc10 = r10 * cA[0] + r11 * cA[3] + r12 * cA[6];
      float rc11 = r10 * cA[1] + r11 * cA[4] + r12 * cA[7];
      float rc12 = r10 * cA[2] + r11 * cA[5] + r12 * cA[8];

      float rc20 = r20 * cA[0] + r21 * cA[3] + r22 * cA[6];
      float rc21 = r20 * cA[1] + r21 * cA[4] + r22 * cA[7];
      float rc22 = r20 * cA[2] + r21 * cA[5] + r22 * cA[8];

      // Compute RCR = cov_B + (R * cov_A) * R^T
      float rcr[9];
      rcr[0] = cB[0] + (rc00 * r00 + rc01 * r01 + rc02 * r02);
      rcr[1] = cB[1] + (rc00 * r10 + rc01 * r11 + rc02 * r12);
      rcr[2] = cB[2] + (rc00 * r20 + rc01 * r21 + rc02 * r22);

      rcr[3] = cB[3] + (rc10 * r00 + rc11 * r01 + rc12 * r02);
      rcr[4] = cB[4] + (rc10 * r10 + rc11 * r11 + rc12 * r12);
      rcr[5] = cB[5] + (rc10 * r20 + rc11 * r21 + rc12 * r22);

      rcr[6] = cB[6] + (rc20 * r00 + rc21 * r01 + rc22 * r02);
      rcr[7] = cB[7] + (rc20 * r10 + rc21 * r11 + rc22 * r12);
      rcr[8] = cB[8] + (rc20 * r20 + rc21 * r21 + rc22 * r22);

      invert3x3Sym(rcr, maha_ptr + i * 9);
    });
  });
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::update_correspondences(
  const Eigen::Isometry3d & trans)
{
  update_correspondences_async(trans).wait();
}

template <typename PointSource, typename PointTarget>
double NanoGICPOneAPI<PointSource, PointTarget>::linearize(
  const Eigen::Isometry3d & trans, Eigen::Matrix<double, 6, 6> * H, Eigen::Matrix<double, 6, 1> * b)
{
  sycl::event ev_maha = update_correspondences_async(trans);

  sycl::queue & q = getQueue();
  const std::size_t n = input_ ? input_->size() : source_num_points_;

  Eigen::Matrix4f trans_f = trans.matrix().cast<float>();
  const float r00 = trans_f(0, 0), r01 = trans_f(0, 1), r02 = trans_f(0, 2), tx = trans_f(0, 3);
  const float r10 = trans_f(1, 0), r11 = trans_f(1, 1), r12 = trans_f(1, 2), ty = trans_f(1, 3);
  const float r20 = trans_f(2, 0), r21 = trans_f(2, 1), r22 = trans_f(2, 2), tz = trans_f(2, 3);

  // 28 doubles per work-group: 21 upper-triangular of H (6x6), 6 of b (6x1), 1 error scalar
  constexpr int kTerms = kLinearizeTerms;
  if (!d_accum_usm_) {
    d_accum_usm_ = sycl::malloc_shared<double>(kMaxReductionGroups * kTerms, q);
  }
  double * accum_usm = d_accum_usm_;

  const sycl::float4 * src_pts = d_source_pts_.ptr();
  const sycl::float4 * tgt_pts = d_target_pts_.ptr();
  const int * corr_ptr = d_correspondences_.ptr();
  const float * maha_ptr = d_mahalanobis_.ptr();
  const bool compute_hb = (H != nullptr && b != nullptr);

  const std::size_t num_groups = std::max<std::size_t>(
    1, std::min(kMaxReductionGroups, (n + kReductionWgSize - 1) / kReductionWgSize));

  q.submit([&](sycl::handler & h) {
     h.depends_on(ev_maha);
     h.parallel_for(
       sycl::nd_range<1>(num_groups * kReductionWgSize, kReductionWgSize),
       [=](sycl::nd_item<1> item) {
         const std::size_t lid = item.get_local_id(0);
         const std::size_t gid = item.get_group(0);
         const std::size_t stride = num_groups * kReductionWgSize;

         double local_acc[kTerms];
         for (int k = 0; k < kTerms; ++k) {
           local_acc[k] = 0.0;
         }

         for (std::size_t i = gid * kReductionWgSize + lid; i < n; i += stride) {
           const int tgt_idx = corr_ptr[i];
           if (tgt_idx < 0) {
             continue;
           }

           const sycl::float4 pA = src_pts[i];
           const sycl::float4 pB = tgt_pts[tgt_idx];
           const float * M = maha_ptr + i * 9;

           const double txA = static_cast<double>(r00 * pA.x() + r01 * pA.y() + r02 * pA.z() + tx);
           const double tyA = static_cast<double>(r10 * pA.x() + r11 * pA.y() + r12 * pA.z() + ty);
           const double tzA = static_cast<double>(r20 * pA.x() + r21 * pA.y() + r22 * pA.z() + tz);

           const double ex = static_cast<double>(pB.x()) - txA;
           const double ey = static_cast<double>(pB.y()) - tyA;
           const double ez = static_cast<double>(pB.z()) - tzA;

           const double m00 = M[0], m01 = M[1], m02 = M[2];
           const double m10 = M[3], m11 = M[4], m12 = M[5];
           const double m20 = M[6], m21 = M[7], m22 = M[8];

           // Me = M * e
           const double mex = m00 * ex + m01 * ey + m02 * ez;
           const double mey = m10 * ex + m11 * ey + m12 * ez;
           const double mez = m20 * ex + m21 * ey + m22 * ez;

           local_acc[27] += ex * mex + ey * mey + ez * mez;

           if (!compute_hb) {
             continue;
           }

           // J = [skew(transed_A), -I_3x3] (3x6)
           const double jx[6] = {0.0, -tzA, tyA, -1.0, 0.0, 0.0};
           const double jy[6] = {tzA, 0.0, -txA, 0.0, -1.0, 0.0};
           const double jz[6] = {-tyA, txA, 0.0, 0.0, 0.0, -1.0};

           double mjx[6], mjy[6], mjz[6];
           for (int c = 0; c < 6; ++c) {
             mjx[c] = m00 * jx[c] + m01 * jy[c] + m02 * jz[c];
             mjy[c] = m10 * jx[c] + m11 * jy[c] + m12 * jz[c];
             mjz[c] = m20 * jx[c] + m21 * jy[c] + m22 * jz[c];
           }

           int idx = 0;
           for (int r = 0; r < 6; ++r) {
             for (int c = r; c < 6; ++c) {
               local_acc[idx++] += jx[r] * mjx[c] + jy[r] * mjy[c] + jz[r] * mjz[c];
             }
           }

           for (int r = 0; r < 6; ++r) {
             local_acc[21 + r] += jx[r] * mex + jy[r] * mey + jz[r] * mez;
           }
         }

         auto grp = item.get_group();
         if (compute_hb) {
           for (int k = 0; k < kTerms; ++k) {
             const double sum_k = sycl::reduce_over_group(grp, local_acc[k], sycl::plus<double>());
             if (lid == 0) {
               accum_usm[gid * kTerms + k] = sum_k;
             }
           }
         } else {
           const double sum_err = sycl::reduce_over_group(grp, local_acc[27], sycl::plus<double>());
           if (lid == 0) {
             accum_usm[gid * kTerms + 27] = sum_err;
           }
         }
       });
   })
    .wait();

  double total_acc[kTerms] = {};
  for (std::size_t g = 0; g < num_groups; ++g) {
    const double * row = accum_usm + g * kTerms;
    if (compute_hb) {
      for (int k = 0; k < kTerms; ++k) {
        total_acc[k] += row[k];
      }
    } else {
      total_acc[27] += row[27];
    }
  }

  double sum_errors = total_acc[27];
  if (H && b) {
    H->setZero();
    b->setZero();
    int idx = 0;
    for (int r = 0; r < 6; ++r) {
      for (int c = r; c < 6; ++c) {
        double val = total_acc[idx++];
        (*H)(r, c) = val;
        (*H)(c, r) = val;
      }
      (*b)(r) = total_acc[21 + r];
    }
  }

  return sum_errors;
}

template <typename PointSource, typename PointTarget>
double NanoGICPOneAPI<PointSource, PointTarget>::compute_error(const Eigen::Isometry3d & trans)
{
  sycl::queue & q = getQueue();
  const std::size_t n = input_ ? input_->size() : source_num_points_;

  Eigen::Matrix4f trans_f = trans.matrix().cast<float>();
  const float r00 = trans_f(0, 0), r01 = trans_f(0, 1), r02 = trans_f(0, 2), tx = trans_f(0, 3);
  const float r10 = trans_f(1, 0), r11 = trans_f(1, 1), r12 = trans_f(1, 2), ty = trans_f(1, 3);
  const float r20 = trans_f(2, 0), r21 = trans_f(2, 1), r22 = trans_f(2, 2), tz = trans_f(2, 3);

  if (!d_accum_usm_) {
    d_accum_usm_ = sycl::malloc_shared<double>(kMaxReductionGroups * kLinearizeTerms, q);
  }
  double * err_usm = d_accum_usm_;

  const sycl::float4 * src_pts = d_source_pts_.ptr();
  const sycl::float4 * tgt_pts = d_target_pts_.ptr();
  const int * corr_ptr = d_correspondences_.ptr();
  const float * maha_ptr = d_mahalanobis_.ptr();

  const std::size_t num_groups = std::max<std::size_t>(
    1, std::min(kMaxReductionGroups, (n + kReductionWgSize - 1) / kReductionWgSize));

  q.submit([&](sycl::handler & h) {
     h.parallel_for(
       sycl::nd_range<1>(num_groups * kReductionWgSize, kReductionWgSize),
       [=](sycl::nd_item<1> item) {
         const std::size_t lid = item.get_local_id(0);
         const std::size_t gid = item.get_group(0);
         const std::size_t stride = num_groups * kReductionWgSize;

         double local_err = 0.0;
         for (std::size_t i = gid * kReductionWgSize + lid; i < n; i += stride) {
           const int tgt_idx = corr_ptr[i];
           if (tgt_idx < 0) {
             continue;
           }

           const sycl::float4 pA = src_pts[i];
           const sycl::float4 pB = tgt_pts[tgt_idx];
           const float * M = maha_ptr + i * 9;

           const double txA = static_cast<double>(r00 * pA.x() + r01 * pA.y() + r02 * pA.z() + tx);
           const double tyA = static_cast<double>(r10 * pA.x() + r11 * pA.y() + r12 * pA.z() + ty);
           const double tzA = static_cast<double>(r20 * pA.x() + r21 * pA.y() + r22 * pA.z() + tz);

           const double ex = static_cast<double>(pB.x()) - txA;
           const double ey = static_cast<double>(pB.y()) - tyA;
           const double ez = static_cast<double>(pB.z()) - tzA;

           const double mex = M[0] * ex + M[1] * ey + M[2] * ez;
           const double mey = M[3] * ex + M[4] * ey + M[5] * ez;
           const double mez = M[6] * ex + M[7] * ey + M[8] * ez;

           local_err += ex * mex + ey * mey + ez * mez;
         }

         const double grp_err =
           sycl::reduce_over_group(item.get_group(), local_err, sycl::plus<double>());
         if (lid == 0) {
           err_usm[gid] = grp_err;
         }
       });
   })
    .wait();

  double total_err = 0.0;
  for (std::size_t g = 0; g < num_groups; ++g) {
    total_err += err_usm[g];
  }
  return total_err;
}

template <typename PointSource, typename PointTarget>
bool NanoGICPOneAPI<PointSource, PointTarget>::calculate_covariances_device_only(
  std::size_t n, KdTreeOneAPI & kdtree, const pcl::oneapi::DeviceArray<sycl::float4> & d_pts,
  pcl::oneapi::DeviceArray<float> & d_covs_out, float & density)
{
  if (n == 0) {
    density = 0.0f;
    return false;
  }

  sycl::queue & q = getQueue();
  const int k = std::min(k_correspondences_, static_cast<int>(n));

  // 1. Zero-copy async batch k-NN search on GPU using reusable DeviceArrays
  sycl::event ev_knn = kdtree.nearestKSearchAsync(
    reinterpret_cast<const float *>(d_pts.ptr()), n, k, d_nn_indices_, d_nn_sq_dists_,
    sizeof(sycl::float4));

  if (d_covs_out.size() < n * 9) {
    d_covs_out.create(n * 9, &q);
  }

  if (!d_density_usm_) {
    d_density_usm_ = sycl::malloc_shared<float>(kMaxReductionGroups, q);
  }
  float * density_sum_usm = d_density_usm_;

  const sycl::float4 * pts_ptr = d_pts.ptr();
  const int * idx_ptr = d_nn_indices_.ptr();
  const float * dist_ptr = d_nn_sq_dists_.ptr();
  float * cov_out_ptr = d_covs_out.ptr();
  const RegularizationMethod reg_method = regularization_method_;
  const float norm_factor = (k > 1) ? static_cast<float>(((k - 1) * (2 + k)) / 2) : 1.0f;

  const std::size_t num_groups = std::max<std::size_t>(
    1, std::min(kMaxReductionGroups, (n + kReductionWgSize - 1) / kReductionWgSize));

  // 2. SYCL kernel chained directly on ev_knn: per-point neighborhood covariance & work-group density reduction
  q.submit([&](sycl::handler & h) {
     h.depends_on(ev_knn);
     h.parallel_for(
       sycl::nd_range<1>(num_groups * kReductionWgSize, kReductionWgSize),
       [=](sycl::nd_item<1> item) {
         const std::size_t lid = item.get_local_id(0);
         const std::size_t gid = item.get_group(0);
         const std::size_t stride = num_groups * kReductionWgSize;

         float local_density = 0.0f;

         for (std::size_t i = gid * kReductionWgSize + lid; i < n; i += stride) {
           const int * nb_idx = idx_ptr + i * static_cast<std::size_t>(k);
           const float * nb_dist = dist_ptr + i * static_cast<std::size_t>(k);

           float dist_sum = 0.0f;
           sycl::float3 mean(0.0f, 0.0f, 0.0f);
           int valid_k = 0;

           for (int j = 0; j < k; ++j) {
             const int pid = nb_idx[j];
             if (pid >= 0 && pid < static_cast<int>(n)) {
               const sycl::float4 p = pts_ptr[pid];
               mean += sycl::float3(p.x(), p.y(), p.z());
               if (j >= 1) {
                 dist_sum += nb_dist[j];
               }
               valid_k++;
             }
           }

           if (valid_k > 0) {
             mean /= static_cast<float>(valid_k);
           }

           local_density += (dist_sum / norm_factor);

           float c00 = 0.0f, c01 = 0.0f, c02 = 0.0f;
           float c11 = 0.0f, c12 = 0.0f, c22 = 0.0f;

           for (int j = 0; j < k; ++j) {
             const int pid = nb_idx[j];
             if (pid >= 0 && pid < static_cast<int>(n)) {
               const sycl::float4 p = pts_ptr[pid];
               const float dx = p.x() - mean.x();
               const float dy = p.y() - mean.y();
               const float dz = p.z() - mean.z();
               c00 += dx * dx;
               c01 += dx * dy;
               c02 += dx * dz;
               c11 += dy * dy;
               c12 += dy * dz;
               c22 += dz * dz;
             }
           }

           const float inv_k = (valid_k > 0) ? (1.0f / static_cast<float>(valid_k)) : 1.0f;
           c00 *= inv_k;
           c01 *= inv_k;
           c02 *= inv_k;
           c11 *= inv_k;
           c12 *= inv_k;
           c22 *= inv_k;

           regularizeCovariance3x3Device(
             c00, c01, c02, c11, c12, c22, reg_method, cov_out_ptr + i * 9);
         }

         const float grp_density =
           sycl::reduce_over_group(item.get_group(), local_density, sycl::plus<float>());
         if (lid == 0) {
           density_sum_usm[gid] = grp_density;
         }
       });
   })
    .wait();

  float total_density = 0.0f;
  for (std::size_t g = 0; g < num_groups; ++g) {
    total_density += density_sum_usm[g];
  }
  density = total_density / static_cast<float>(n);
  return true;
}

template <typename PointSource, typename PointTarget>
void NanoGICPOneAPI<PointSource, PointTarget>::downloadCovariancesFromDevice(
  const pcl::oneapi::DeviceArray<float> & d_covs, std::size_t n, CovarianceList & covariances) const
{
  std::vector<float> host_covs(n * 9);
  sycl::queue & q = getQueue();
  q.memcpy(host_covs.data(), d_covs.ptr(), n * 9 * sizeof(float)).wait_and_throw();

  covariances.resize(n);
#pragma omp parallel for num_threads(num_threads_)
  for (int i = 0; i < static_cast<int>(n); ++i) {
    auto & C = covariances[i];
    C.setZero();
    const float * src = host_covs.data() + static_cast<std::size_t>(i) * 9;
    C(0, 0) = src[0];
    C(0, 1) = src[1];
    C(0, 2) = src[2];
    C(1, 0) = src[3];
    C(1, 1) = src[4];
    C(1, 2) = src[5];
    C(2, 0) = src[6];
    C(2, 1) = src[7];
    C(2, 2) = src[8];
  }
}

template <typename PointSource, typename PointTarget>
template <typename PointT>
bool NanoGICPOneAPI<PointSource, PointTarget>::calculate_covariances_oneapi(
  const typename pcl::PointCloud<PointT>::ConstPtr & cloud, KdTreeOneAPI & kdtree,
  pcl::oneapi::DeviceArray<sycl::float4> & d_pts_out, bool & pts_dev_synced,
  pcl::oneapi::DeviceArray<float> & d_covs_out, CovarianceList & covariances, float & density)
{
  if (!cloud || cloud->empty()) {
    covariances.clear();
    density = 0.0f;
    return false;
  }

  sycl::queue & q = getQueue();
  const std::size_t n = cloud->size();

  // 1. Reuse device point coordinates uploaded in setInputSource/setInputTarget
  if (!pts_dev_synced || d_pts_out.size() < n) {
    uploadCloudAsFloat4<PointT>(cloud, q, d_pts_out);
    pts_dev_synced = true;
  }

  if (!calculate_covariances_device_only(n, kdtree, d_pts_out, d_covs_out, density)) {
    return false;
  }

  downloadCovariancesFromDevice(d_covs_out, n, covariances);
  return true;
}

}  // namespace oneapi
}  // namespace nano_gicp

template class nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType>;
template class nano_gicp::oneapi::NanoGICPOneAPI<pcl::PointXYZ, pcl::PointXYZ>;
