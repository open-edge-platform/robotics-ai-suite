/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2009, Willow Garage, Inc.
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

#ifndef PCL_ONEAPI_SAMPLE_CONSENSUS_IMPL_SAC_MODEL_PLANE_H_
#define PCL_ONEAPI_SAMPLE_CONSENSUS_IMPL_SAC_MODEL_PLANE_H_

#include <pcl/common/concatenate.h>
#include <pcl/common/eigen.h>
#include <pcl/oneapi/common/centroid.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/oneapi/utils/common.h>
#include <pcl/for_each_type.h>

#include <cmath>

namespace pcl {
namespace oneapi {

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
bool
SampleConsensusModelPlane<PointT>::isSampleGood(const IndicesDev& samples) const
{
  if (samples.size() != sample_size_) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::isSampleGood] Wrong number of "
              "samples (is %lu, should be %lu)!\n",
              samples.size(),
              sample_size_);
    return (false);
  }
  // Get the values at the two points
  pcl::Vector3fMapConst p0 = (*input_)[samples[0]].getVector3fMap();
  pcl::Vector3fMapConst p1 = (*input_)[samples[1]].getVector3fMap();
  pcl::Vector3fMapConst p2 = (*input_)[samples[2]].getVector3fMap();

  float norm;
  const Eigen::Vector3f cross = (p1 - p0).cross(p2 - p0);

  if (sycl::isnan(cross.x()) || sycl::isnan(cross.y()) || sycl::isnan(cross.z())) {
    return true;
  }
  else {
    norm = cross.stableNorm();
  }

  if (norm < Eigen::NumTraits<float>::dummy_precision()) {
    PCL_ERROR("[pcl::SampleConsensusModelPlane::isSampleGood] Sample points too "
              "similar or collinear!\n");
    return (false);
  }

  return (true);
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
bool
SampleConsensusModelPlane<PointT>::computeModelCoefficients(
    const IndicesDev& samples, Eigen::VectorXf& model_coefficients) const
{
  // Need 3 samples
  if (samples.size() != sample_size_) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::computeModelCoefficients] "
              "Invalid set of samples given (%lu)!\n",
              samples.size());
    return (false);
  }

  pcl::Vector3fMapConst p0 = (*input_)[samples[0]].getVector3fMap();
  pcl::Vector3fMapConst p1 = (*input_)[samples[1]].getVector3fMap();
  pcl::Vector3fMapConst p2 = (*input_)[samples[2]].getVector3fMap();

  const Eigen::Vector3f cross = (p1 - p0).cross(p2 - p0);

  if (sycl::isnan(cross.x()) || sycl::isnan(cross.y()) || sycl::isnan(cross.z())) {
    model_coefficients.resize(model_size_);
    model_coefficients.setConstant(std::numeric_limits<float>::quiet_NaN());

    return false;
  }
  const float crossNorm = cross.stableNorm();

  // Checking for collinearity here
  if (crossNorm < Eigen::NumTraits<float>::dummy_precision()) {
    PCL_ERROR("[pcl::SampleConsensusModelPlane::computeModelCoefficients] Chosen "
              "samples are collinear!\n");
    return (false);
  }

  // Compute the plane coefficients from the 3 given points in a straightforward manner
  // calculate the plane normal n = (p2-p1) x (p3-p1) = cross (p2-p1, p3-p1)
  model_coefficients.resize(model_size_);
  model_coefficients.template head<3>() = cross / crossNorm;

  // ... + d = 0
  model_coefficients[3] = -1.0f * (model_coefficients.template head<3>().dot(p0));
  /*
  std::cout << "samples=" << samples[0] << "," << samples[1] << "," << samples[2] <<
"\n";

  pcl::Array4fMapConst p0 = (*input_)[samples[0]].getArray4fMap ();
  pcl::Array4fMapConst p1 = (*input_)[samples[1]].getArray4fMap ();
  pcl::Array4fMapConst p2 = (*input_)[samples[2]].getArray4fMap ();

  //std::cout << "p0=" << p0[0] << "," << p0[1] << "," << p0[2] << "\n";
  //std::cout << "p1=" << p1[0] << "," << p1[1] << "," << p1[2] << "\n";
  //std::cout << "p2=" << p2[0] << "," << p2[1] << "," << p2[2] << "\n";

  // Compute the segment values (in 3d) between p1 and p0
  Eigen::Array4f p1p0 = p1 - p0;
  // Compute the segment values (in 3d) between p2 and p0
  Eigen::Array4f p2p0 = p2 - p0;

  // Avoid some crashes by checking for collinearity here
  Eigen::Array4f dy1dy2 = p1p0 / p2p0;

//   std::cout << "dy1dy2=" << dy1dy2[0] << "," << dy1dy2[1] << "," << dy1dy2[3] <<
"\n"; if ( (dy1dy2[0] == dy1dy2[1]) && (dy1dy2[2] == dy1dy2[1]) )          // Check for
collinearity
  {
    return (false);
  }

  // Compute the plane coefficients from the 3 given points in a straightforward manner
  // calculate the plane normal n = (p2-p1) x (p3-p1) = cross (p2-p1, p3-p1)
  model_coefficients.resize (model_size_);
  model_coefficients[0] = p1p0[1] * p2p0[2] - p1p0[2] * p2p0[1];
  model_coefficients[1] = p1p0[2] * p2p0[0] - p1p0[0] * p2p0[2];
  model_coefficients[2] = p1p0[0] * p2p0[1] - p1p0[1] * p2p0[0];
  model_coefficients[3] = 0.0f;

  // Normalize
  model_coefficients.normalize ();

  // ... + d = 0
  model_coefficients[3] = -1.0f * (model_coefficients.template head<4>().dot (p0.matrix
()));
  */

  PCL_DEBUG("[pcl::oneapi::SampleConsensusModelPlane::computeModelCoefficients] Model "
            "is (%g,%g,%g,%g).\n",
            model_coefficients[0],
            model_coefficients[1],
            model_coefficients[2],
            model_coefficients[3]);
  return (true);
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
SampleConsensusModelPlane<PointT>::getDistancesToModel(
    const Eigen::VectorXf& model_coefficients, std::vector<double>& distances) const
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::getDistancesToModel] Given "
              "model is invalid!\n");
    return;
  }

  distances.resize(indices_->size());

  // Iterate through the 3d points and calculate the distances from them to the plane
  for (std::size_t i = 0; i < indices_->size(); ++i) {
    // Calculate the distance from the point to the plane normal as the dot product
    // D = (P-A).N/|N|
    /*distances[i] = std::abs (model_coefficients[0] * (*input_)[(*indices_)[i]].x +
                         model_coefficients[1] * (*input_)[(*indices_)[i]].y +
                         model_coefficients[2] * (*input_)[(*indices_)[i]].z +
                         model_coefficients[3]);*/
    Eigen::Vector4f pt((*input_)[(*indices_)[i]].x,
                       (*input_)[(*indices_)[i]].y,
                       (*input_)[(*indices_)[i]].z,
                       1.0f);
    distances[i] = std::abs(model_coefficients.dot(pt));
  }
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
SampleConsensusModelPlane<PointT>::selectWithinDistance(
    const Eigen::VectorXf& model_coefficients,
    const double threshold,
    IndicesDev& inliers)
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::selectWithinDistance] Given "
              "model is invalid!\n");
    return;
  }

  inliers.clear();
  error_sqr_dists_.clear();

  sycl::float4 coefficients;
  coefficients.x() = model_coefficients[0];
  coefficients.y() = model_coefficients[1];
  coefficients.z() = model_coefficients[2];
  coefficients.w() = model_coefficients[3];

  const int total_size = input_->size();
  const int BZ = 128;
  const int thread_num = (total_size + BZ - 1) / BZ;

  DeviceArray<std::size_t> counter_buffer(1, &getQueue());
  counter_buffer[0] = 0;

  DeviceArray<int> indices_out(indices_->size(), &getQueue());
  DeviceArray<float> err_sqr_dists_out(indices_->size(), &getQueue());

  getQueue()
      .submit([&](sycl::handler& h) {
        auto input_ptr = input_->points.ptr();
        auto indices_ptr = indices_->ptr();
        auto counter_ptr = counter_buffer.ptr();
        float threshold_float = (float)threshold;
        auto indices_out_ptr = indices_out.ptr();
        auto err_sqr_dists_out_ptr = err_sqr_dists_out.ptr();

        h.parallel_for(thread_num, [=](auto& i) {
          int process_element =
              ((i + 1) * BZ < total_size) ? BZ : (total_size - i * BZ);

          for (int index = 0; index < process_element; index++) {
            auto current_idx = i * BZ + index;
            sycl::float4 pt(input_ptr[indices_ptr[current_idx]].x,
                            input_ptr[indices_ptr[current_idx]].y,
                            input_ptr[indices_ptr[current_idx]].z,
                            1.0f);
            float distance = sycl::fabs(sycl::dot(pt, coefficients));
            if (distance < threshold_float) {
              sycl::atomic_ref<size_t,
                               sycl::memory_order::relaxed,
                               sycl::memory_scope::system,
                               sycl::access::address_space::global_space>
                  counter(counter_ptr[0]);
              auto out_idx = counter.fetch_add(1);
              indices_out_ptr[out_idx] = current_idx;
              err_sqr_dists_out_ptr[out_idx] = distance;
            }
          }
        });
      })
      .wait();

  const auto total_inliers = counter_buffer[0];
  inliers.create(total_inliers, &getQueue());
  inliers.upload(indices_out.ptr(), total_inliers);

  error_sqr_dists_.resize(total_inliers);
  err_sqr_dists_out.download(error_sqr_dists_.data(), 0, total_inliers);
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
inline void
SampleConsensusModelPlane<PointT>::countWithinDistance(
    const Eigen::VectorXf& model_coefficients,
    const double threshold,
    DeviceArray<std::size_t>& inlier_count_buffer) const
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::countWithinDistance] Given "
              "model is invalid!\n");
    inlier_count_buffer[0] = 0;
    return;
  }

  sycl::float4 coefficients;
  coefficients.x() = model_coefficients[0];
  coefficients.y() = model_coefficients[1];
  coefficients.z() = model_coefficients[2];
  coefficients.w() = model_coefficients[3];

  inlier_count_buffer[0] = 0;

  const int total_size = input_->size();

#if 1
  const int BZ = 128;
  const int thread_num = (total_size + BZ - 1) / BZ;

  getQueue()
      .submit([&](sycl::handler& h) {
        auto input_ptr = input_->points.ptr();
        auto indices_ptr = indices_->ptr();
        auto counter_ptr = inlier_count_buffer.ptr();
        float threshold_float = (float)threshold;

        h.parallel_for(thread_num, [=](auto& i) {
          int sum = 0;
          int process_element =
              ((i + 1) * BZ < total_size) ? BZ : (total_size - i * BZ);

          for (int index = 0; index < process_element; index++) {
            sycl::float4 pt(input_ptr[indices_ptr[i * BZ + index]].x,
                            input_ptr[indices_ptr[i * BZ + index]].y,
                            input_ptr[indices_ptr[i * BZ + index]].z,
                            1.0f);
            sum += sycl::fabs(sycl::dot(pt, coefficients)) < threshold_float;
          }

          sycl::atomic_ref<size_t,
                           sycl::memory_order::relaxed,
                           sycl::memory_scope::system,
                           sycl::access::address_space::global_space>
              counter(counter_ptr[0]);
          counter.fetch_add(sum);
        });
      })
      .wait();

#else
  const int BZ = 128;
  const int ITEMS_PER_THREAD = 2;
  const size_t thread_num = align(align(total_size, BZ), ITEMS_PER_THREAD);
  sycl::range global{thread_num};
  sycl::range local{BZ};

  getQueue()
      .submit([&](sycl::handler& h) {
        auto input_ptr = input_->points.ptr();
        auto indices_ptr = indices_->ptr();
        auto counter_ptr = inlier_count_buffer.ptr();
        float threshold_float = (float)threshold;

        h.parallel_for(
            sycl::nd_range<1>(global, local),
            sycl::reduction(counter_ptr, sycl::plus<>()),
            [=](sycl::nd_item<1> it, auto& counter_ptr)
                [[sycl::reqd_sub_group_size(16)]] {
                  auto i = it.get_global_linear_id();

                  int process_element = ((i + 1) * ITEMS_PER_THREAD < total_size)
                                            ? ITEMS_PER_THREAD
                                            : (total_size - i * ITEMS_PER_THREAD);
                  int sum = 0;
                  for (int ii = 0; ii < process_element; ii++) {
                    sycl::float4 pt(input_ptr[indices_ptr[i * ITEMS_PER_THREAD + ii]].x,
                                    input_ptr[indices_ptr[i * ITEMS_PER_THREAD + ii]].y,
                                    input_ptr[indices_ptr[i * ITEMS_PER_THREAD + ii]].z,
                                    1.0f);
                    sum += sycl::fabs(sycl::dot(pt, coefficients)) < threshold_float;
                  }
                  counter_ptr += sum;
                });
      })
      .wait();

#endif
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
SampleConsensusModelPlane<PointT>::optimizeModelCoefficients(
    const IndicesDev& inliers,
    const Eigen::VectorXf& model_coefficients,
    Eigen::VectorXf& optimized_coefficients) const
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::optimizeModelCoefficients] "
              "Given model is invalid!\n");
    optimized_coefficients = model_coefficients;
    return;
  }

  // Need more than the minimum sample size to make a difference
  if (inliers.size() <= sample_size_) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::optimizeModelCoefficients] Not "
              "enough inliers found to optimize model coefficients (%lu)! Returning "
              "the same coefficients.\n",
              inliers.size());
    optimized_coefficients = model_coefficients;
    return;
  }

  // Use Least-Squares to fit the plane through all the given sample points and find out
  // its coefficients
  EIGEN_ALIGN16 Eigen::Matrix3f covariance_matrix;
  Eigen::Vector4f xyz_centroid;

  computeMeanAndCovarianceMatrix(*input_, inliers, covariance_matrix, xyz_centroid);

  // Compute the model coefficients
  EIGEN_ALIGN16 Eigen::Vector3f::Scalar eigen_value;
  EIGEN_ALIGN16 Eigen::Vector3f eigen_vector;
  pcl::eigen33(covariance_matrix, eigen_value, eigen_vector);

  // Hessian form (D = nc . p_plane (centroid here) + p)
  optimized_coefficients.resize(model_size_);
  optimized_coefficients[0] = eigen_vector[0];
  optimized_coefficients[1] = eigen_vector[1];
  optimized_coefficients[2] = eigen_vector[2];
  optimized_coefficients[3] = 0.0f;
  optimized_coefficients[3] = -1.0f * optimized_coefficients.dot(xyz_centroid);

  // Make sure it results in a valid model
  if (!isModelValid(optimized_coefficients)) {
    optimized_coefficients = model_coefficients;
  }
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
void
SampleConsensusModelPlane<PointT>::projectPoints(
    const IndicesDev& inliers,
    const Eigen::VectorXf& model_coefficients,
    PointCloudDev& projected_points,
    bool copy_data_fields) const
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::projectPoints] Given model is "
              "invalid!\n");
    return;
  }

  projected_points.header = input_->header;
  projected_points.is_dense = input_->is_dense;

  Eigen::Vector4f mc(
      model_coefficients[0], model_coefficients[1], model_coefficients[2], 0.0f);

  // normalize the vector perpendicular to the plane...
  mc.normalize();
  // ... and store the resulting normal as a local copy of the model coefficients
  Eigen::Vector4f tmp_mc = model_coefficients;
  tmp_mc[0] = mc[0];
  tmp_mc[1] = mc[1];
  tmp_mc[2] = mc[2];

  // Copy all the data fields from the input cloud to the projected one?
  // TODO create sycl kernel for this
  if (copy_data_fields) {
    // Allocate enough space and copy the basics
    projected_points.resize(input_->size());
    projected_points.width = input_->width;
    projected_points.height = input_->height;

    using FieldList = typename pcl::traits::fieldList<PointT>::type;
    // Iterate over each point
    for (std::size_t i = 0; i < input_->size(); ++i)
      // Iterate over each dimension
      pcl::for_each_type<FieldList>(
          NdConcatenateFunctor<PointT, PointT>((*input_)[i], projected_points[i]));

    // Iterate through the 3d points and calculate the distances from them to the plane
    for (const auto& inlier : inliers) {
      // Calculate the distance from the point to the plane
      Eigen::Vector4f p(
          (*input_)[inlier].x, (*input_)[inlier].y, (*input_)[inlier].z, 1);
      // use normalized coefficients to calculate the scalar projection
      float distance_to_plane = tmp_mc.dot(p);

      pcl::Vector4fMap pp = projected_points[inlier].getVector4fMap();
      pp.matrix() =
          p - mc * distance_to_plane; // mc[3] = 0, therefore the 3rd coordinate is safe
    }
  }
  else {
    // Allocate enough space and copy the basics
    projected_points.resize(inliers.size());
    projected_points.width = inliers.size();
    projected_points.height = 1;

    using FieldList = typename pcl::traits::fieldList<PointT>::type;
    // Iterate over each point
    for (std::size_t i = 0; i < inliers.size(); ++i) {
      // Iterate over each dimension
      pcl::for_each_type<FieldList>(NdConcatenateFunctor<PointT, PointT>(
          (*input_)[inliers[i]], projected_points[i]));
    }

    // Iterate through the 3d points and calculate the distances from them to the plane
    for (std::size_t i = 0; i < inliers.size(); ++i) {
      // Calculate the distance from the point to the plane
      Eigen::Vector4f p((*input_)[inliers[i]].x,
                        (*input_)[inliers[i]].y,
                        (*input_)[inliers[i]].z,
                        1.0f);
      // use normalized coefficients to calculate the scalar projection
      float distance_to_plane = tmp_mc.dot(p);

      pcl::Vector4fMap pp = projected_points[i].getVector4fMap();
      pp.matrix() =
          p - mc * distance_to_plane; // mc[3] = 0, therefore the 3rd coordinate is safe
    }
  }
}

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
bool
SampleConsensusModelPlane<PointT>::doSamplesVerifyModel(
    const std::set<index_t>& indices,
    const Eigen::VectorXf& model_coefficients,
    const double threshold) const
{
  // Needs a valid set of model coefficients
  if (!isModelValid(model_coefficients)) {
    PCL_ERROR("[pcl::oneapi::SampleConsensusModelPlane::doSamplesVerifyModel] Given "
              "model is invalid!\n");
    return (false);
  }

  for (const auto& index : indices) {
    Eigen::Vector4f pt(
        (*input_)[index].x, (*input_)[index].y, (*input_)[index].z, 1.0f);
    if (std::abs(model_coefficients.dot(pt)) > threshold) {
      return (false);
    }
  }

  return (true);
}

} // namespace oneapi
} // namespace pcl

#define PCL_INSTANTIATE_SampleConsensusModelPlane(T)                                   \
  template class PCL_EXPORTS pcl::oneapi::SampleConsensusModelPlane<T>;

#endif // PCL_ONEAPI_SAMPLE_CONSENSUS_IMPL_SAC_MODEL_PLANE_H_
