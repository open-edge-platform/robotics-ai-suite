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

#ifndef PCL_ONEAPI_SAMPLE_CONSENSUS_IMPL_RANSAC_H_
#define PCL_ONEAPI_SAMPLE_CONSENSUS_IMPL_RANSAC_H_

#include <pcl/oneapi/sample_consensus/ransac.h>

#include <chrono>
inline double
getTimeStamp()
{
  namespace sc = std::chrono;
  sc::system_clock::duration d = sc::system_clock::now().time_since_epoch();
  sc::seconds s = sc::duration_cast<sc::seconds>(d);
  return s.count() + (sc::duration_cast<sc::microseconds>(d - s).count()) / 1e6;
}

namespace pcl {
namespace oneapi {

//////////////////////////////////////////////////////////////////////////
template <typename PointT>
bool
RandomSampleConsensus<PointT>::computeModel(int)
{
  // Warn and exit if no threshold was set
  if (threshold_ == std::numeric_limits<double>::max()) {
    PCL_ERROR("[pcl::RandomSampleConsensus::computeModel] No threshold set!\n");
    return (false);
  }

  iterations_ = 0;
  std::size_t n_best_inliers_count = 0;
  double k = std::numeric_limits<double>::max();

  IndicesDev selection;
  Eigen::VectorXf model_coefficients(sac_model_->getModelSize());

  const double log_probability = std::log(1.0 - probability_);
  const double one_over_indices =
      1.0 / static_cast<double>(sac_model_->getIndices()->size());

  DeviceArray<std::size_t> inlier_count_buffer(1, &sac_model_->getQueue());

  while (iterations_ < k) {
    sac_model_->getSamples(iterations_,
                           selection); // The random number generator used when choosing
                                       // the samples should not be called in parallel
    if (selection.empty()) {
      PCL_ERROR(
          "[pcl::RandomSampleConsensus::computeModel] No samples could be selected!\n");
      break;
    }

    // Search for inliers in the point cloud for the current plane model M
    if (!sac_model_->computeModelCoefficients(
            selection, model_coefficients)) // This function has to be thread-safe
    {
      iterations_++;
      if (iterations_ > max_iterations_) {
        PCL_DEBUG("[pcl::oneapi::sample_consensus::RandomSampleConsensus::computeModel]"
                  " RANSAC reached the maximum number of trials.\n");
        break;
      }
      continue;
    }

    sac_model_->countWithinDistance(
        model_coefficients,
        threshold_,
        inlier_count_buffer); // This functions has to be thread-safe. Most work is done
                              // here

    std::size_t n_inliers_count = inlier_count_buffer[0];

    if (n_inliers_count >
        n_best_inliers_count) // This condition is false most of the time, and the
                              // critical region is not entered, hopefully leading to
                              // more efficient concurrency
    {
      n_best_inliers_count =
          n_inliers_count; // This write and the previous read of n_best_inliers_count
                           // must be consecutive and must not be interrupted!

      // Save the current model/inlier/coefficients selection as being the best so far
      model_ = selection;
      model_coefficients_ = model_coefficients;

      // Compute the k parameter (k=std::log(z)/std::log(1-w^n))
      const double w = static_cast<double>(n_best_inliers_count) * one_over_indices;
      double p_no_outliers = 1.0 - std::pow(w, static_cast<double>(selection.size()));
      p_no_outliers = (std::max)(std::numeric_limits<double>::epsilon(),
                                 p_no_outliers); // Avoid division by -Inf
      p_no_outliers = (std::min)(1.0 - std::numeric_limits<double>::epsilon(),
                                 p_no_outliers); // Avoid division by 0.
      k = log_probability / std::log(p_no_outliers);
    }

    ++iterations_;
    if (iterations_ > max_iterations_) {
      PCL_DEBUG("[pcl::oneapi::sample_consensus::RandomSampleConsensus::computeModel] "
                "RANSAC reached the maximum number of trials.\n");
      break;
    }
  }

  PCL_DEBUG("[pcl::RandomSampleConsensus::computeModel] Model: %lu size, %u inliers.\n",
            model_.size(),
            n_best_inliers_count);

  if (model_.empty()) {
    PCL_ERROR("[pcl::RandomSampleConsensus::computeModel] RANSAC found no model.\n");
    inliers_.clear();
    return (false);
  }

  // Get the set of inliers that correspond to the best model found so far
  sac_model_->selectWithinDistance(model_coefficients_, threshold_, inliers_);

  return (true);
}

} // namespace oneapi
} // namespace pcl

#define PCL_INSTANTIATE_RandomSampleConsensus(T)                                       \
  template class PCL_EXPORTS pcl::oneapi::RandomSampleConsensus<T>;

#endif // PCL_SAMPLE_CONSENSUS_IMPL_RANSAC_H_
