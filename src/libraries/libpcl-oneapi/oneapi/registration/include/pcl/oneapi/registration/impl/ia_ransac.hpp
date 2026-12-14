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
 * $Id$
 *
 */

#ifndef PCL_ONEAPI_REGISTRATION_IMPL_IA_RANSAC_HPP_
#define PCL_ONEAPI_REGISTRATION_IMPL_IA_RANSAC_HPP_

#include <pcl/common/distances.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/registration/ia_ransac.h>
#include <pcl/oneapi/utils/segmented_sort.h>

#include <tbb/tbb.h>

#include <chrono>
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

namespace pcl {
namespace oneapi {

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::setSourceFeatures(
    const FeatureCloudConstPtr& features)
{
  if (features == nullptr || features->empty()) {
    PCL_ERROR(
        "[pcl::%s::setSourceFeatures] Invalid or empty point cloud dataset given!\n",
        getClassName().c_str());
    return;
  }
  input_features_ = features;
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::setTargetFeatures(
    const FeatureCloudConstPtr& features)
{
  if (features == nullptr || features->empty()) {
    PCL_ERROR(
        "[pcl::%s::setTargetFeatures] Invalid or empty point cloud dataset given!\n",
        getClassName().c_str());
    return;
  }
  target_features_ = features;
  feature_tree_->setInputCloud(target_features_);
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::selectSamples(
    const PointCloudSource& cloud,
    unsigned int nr_samples,
    float min_sample_distance,
    pcl::Indices& sample_indices)
{
  if (nr_samples > cloud.size()) {
    PCL_ERROR("[pcl::%s::selectSamples] ", getClassName().c_str());
    PCL_ERROR("The number of samples (%u) must not be greater than the number of "
              "points (%zu)!\n",
              nr_samples,
              static_cast<std::size_t>(cloud.size()));
    return;
  }

  // Iteratively draw random samples until nr_samples is reached
  index_t iterations_without_a_sample = 0;
  const auto max_iterations_without_a_sample = 3 * cloud.size();
  sample_indices.clear();
  while (sample_indices.size() < nr_samples) {
    // Choose a sample at random
    const auto sample_index = getRandomIndex(cloud.size());

    // Check to see if the sample is 1) unique and 2) far away from the other samples
    bool valid_sample = true;
    for (const auto& sample_idx : sample_indices) {
      float distance_between_samples =
          euclideanDistance(cloud[sample_index], cloud[sample_idx]);

      if (sample_index == sample_idx ||
          distance_between_samples < min_sample_distance) {
        valid_sample = false;
        break;
      }
    }

    // If the sample is valid, add it to the output
    if (valid_sample) {
      sample_indices.push_back(sample_index);
      iterations_without_a_sample = 0;
    }
    else
      ++iterations_without_a_sample;

    // If no valid samples can be found, relax the inter-sample distance requirements
    if (static_cast<std::size_t>(iterations_without_a_sample) >=
        max_iterations_without_a_sample) {
      PCL_WARN("[pcl::%s::selectSamples] ", getClassName().c_str());
      PCL_WARN("No valid sample found after %zu iterations. Relaxing "
               "min_sample_distance_ to %f\n",
               static_cast<std::size_t>(iterations_without_a_sample),
               0.5 * min_sample_distance);

      min_sample_distance_ *= 0.5f;
      min_sample_distance = min_sample_distance_;
      iterations_without_a_sample = 0;
    }
  }
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::
    findSimilarFeatures(const FeatureCloud& input_features,
                        const pcl::Indices& sample_indices,
                        pcl::Indices& corresponding_indices)
{
  pcl::Indices nn_indices(k_correspondences_);
  std::vector<float> nn_distances(k_correspondences_);

  corresponding_indices.resize(sample_indices.size());
  for (std::size_t i = 0; i < sample_indices.size(); ++i) {
    // Find the k features nearest to input_features[sample_indices[i]]
    feature_tree_->nearestKSearch(input_features,
                                  sample_indices[i],
                                  k_correspondences_,
                                  nn_indices,
                                  nn_distances);

    // Select one at random and add it to corresponding_indices
    const auto random_correspondence = getRandomIndex(k_correspondences_);
    corresponding_indices[i] = nn_indices[random_correspondence];
  }
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::
    findSimilarFeatures(const pcl::Indices& sample_indices,
                        pcl::Indices& corresponding_indices,
                        int* k_indice)
{
  corresponding_indices.resize(sample_indices.size());
  for (std::size_t i = 0; i < sample_indices.size(); ++i) {
    // Select one at random and add it to corresponding_indices
    const int random_correspondence = getRandomIndex(k_correspondences_);
    corresponding_indices[i] =
        k_indice[sample_indices[i] * k_correspondences_ + random_correspondence];
  }
}

template <typename PointSource, typename PointTarget, typename FeatureT>
float
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::computeErrorMetric(
    const PointCloudSource& cloud, float)
{
  pcl::Indices nn_index(1);
  std::vector<float> nn_distance(1);

  const ErrorFunctor& compute_error = *error_functor_;
  float error = 0;

  pcl::oneapi::DeviceArray2D<int> nn_indices;
  pcl::oneapi::DeviceArray2D<float> nn_dists;

  if (!tree_)
    return (std::numeric_limits<double>::max());
  tree_->nearestKSearch(cloud.makeShared(), 1, nn_indices, nn_dists);

  for (int i = 0; i < nn_dists.rows(); i++)
    error += compute_error(nn_dists[i][0]);

  return (error);
}

template <typename PointSource, typename PointTarget, typename FeatureT>
std::vector<float>
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::computeErrorMetric(
    const PointCloudSource& cloud, int individual_cloud_size, float)
{
  const ErrorFunctor& compute_error = *error_functor_;

  pcl::oneapi::DeviceArray<int> nn_indices;
  pcl::oneapi::DeviceArray<float> nn_dists;
  pcl::oneapi::DeviceArray<int> splits;

  if (!tree_)
    return (std::vector<float>(std::numeric_limits<float>::max(), max_iterations_));
  tree_->nearestKSearch(cloud.makeShared(), 1, nn_indices, nn_dists, splits);

  std::vector<float> res;
  res.reserve(nn_dists.size());
  int num = 0;
  float error = 0;
  for (int i = 0; i < nn_dists.size(); i++) {
    if (num == individual_cloud_size) {
      res.push_back(error);
      num = 0;
      error = 0;
    }

    num++;
    error += compute_error(nn_dists[i]);
  }
  res.push_back(error); // last one

  return (res);
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::
    calculateAllDistanceAndSortK()
{
  // use algorithm like matrix multiply
  // caculate all possible distance and sort the first K distance

  int input_num = input_features_->size();
  int target_num = target_features_->size();
  int feature_size = sizeof(FeatureT) / sizeof(float); // normally 33 floats

  // malloc device memory
  input_memory_.create(input_num * feature_size, &getQueue());
  target_memory_.create(target_num * feature_size, &getQueue());
  all_indice_memory_.create(target_num * input_num, &getQueue());
  k_indice_memory_.create(k_correspondences_ * input_num, &getQueue());
  all_distance_memory_.create(target_num * input_num,
                              &getQueue()); // row = input_num, col = target_num.

  // memory pointer
  float* input_memory = input_memory_.ptr();
  float* target_memory = target_memory_.ptr();
  int* all_indice_memory = all_indice_memory_.ptr();
  int* k_indice_memory = k_indice_memory_.ptr();
  float* all_distance_memory = all_distance_memory_.ptr();

  // copy to device memory
  input_memory_.upload((float*)input_features_->points.data(),
                       input_num * feature_size);
  target_memory_.upload((float*)target_features_->points.data(),
                        target_num * feature_size);

  // calculate distance
  getQueue()
      .submit([&](sycl::handler& h) {
        const int thread_x = target_num;
        const int thread_y = input_num;
        const int const_feature_size = feature_size;

        const int thread_x_group_size = LOCAL_WORK_ITEM_SIZE;
        const int thread_y_group_size = LOCAL_WORK_ITEM_SIZE;
        const int thread_x_pitched = align(thread_x, thread_x_group_size);
        const int thread_y_pitched = align(thread_y, thread_y_group_size);

        sycl::local_accessor<float, 2> slm_input_memory(sycl::range<2>(40, 20), h);
        sycl::local_accessor<float, 2> slm_target_memory(sycl::range<2>(20, 40), h);

        h.parallel_for(
            sycl::nd_range<2>(sycl::range<2>(thread_x_pitched, thread_y_pitched),
                              sycl::range<2>(thread_x_group_size, thread_y_group_size)),
            [=](auto i) {
              int index_x = i.get_global_id(0);
              int index_y = i.get_global_id(1);

              int local_index_x = i.get_local_id(0);
              int local_index_y = i.get_local_id(1);

              slm_input_memory[local_index_x][local_index_y] =
                  input_memory[index_y * const_feature_size + local_index_x];
              slm_input_memory[local_index_x + 20][local_index_y] =
                  input_memory[index_y * const_feature_size + local_index_x + 20];
              slm_target_memory[local_index_x][local_index_y] =
                  target_memory[index_x * const_feature_size + local_index_y];
              slm_target_memory[local_index_x][local_index_y + 20] =
                  target_memory[index_x * const_feature_size + local_index_y + 20];
              sycl::group_barrier(i.get_group());

              if (index_x >= thread_x || index_y >= thread_y)
                return;

              float distance = 0.0f;
              for (int i = 0; i < const_feature_size; i++) {
                // GPU SLM access
                distance += (slm_input_memory[i][local_index_y] -
                             slm_target_memory[local_index_x][i]) *
                            (slm_input_memory[i][local_index_y] -
                             slm_target_memory[local_index_x][i]);
              }

              all_distance_memory[index_x + index_y * thread_x] = distance;
            });
      })
      .wait();

  /////////////////////////////////////
  // oneapi/utils/segmentedsortpairs //
  /////////////////////////////////////

  sorted_distance_memory_.create(input_num * target_num, &getQueue());
  sorted_indice_memory_.create(input_num * target_num, &getQueue());
  segment_offset_memory_.create(input_num + 1, &getQueue());

  // assign unsort_indice
  getQueue()
      .submit([&](sycl::handler& h) {
        const int thread_x = target_num;
        const int thread_y = input_num;
        const int width = thread_x;

        h.parallel_for(sycl::range<2>(thread_x, thread_y), [=](auto id) {
          int index_x = id[0];
          int index_y = id[1];
          int index_out = index_y * width + index_x;
          all_indice_memory[index_out] = index_x;
        });
      })
      .wait();

  // assign segment_offset
  getQueue()
      .submit([&](sycl::handler& h) {
        const int thread_num = input_num + 1;
        int* device_offset = segment_offset_memory_.ptr();

        h.parallel_for(thread_num,
                       [=](auto id) { device_offset[id] = id * target_num; });
      })
      .wait();

  // auto tt1 = get_time_point();
  pcl::oneapi::SegmentedSortPairs(getQueue(),
                                  all_distance_memory_,
                                  all_indice_memory_,
                                  sorted_distance_memory_,
                                  sorted_indice_memory_,
                                  segment_offset_memory_,
                                  input_num * target_num,
                                  input_num);
  // auto tt2 = get_time_point();
  // std::cout << " ------------------------------ " << std::endl;
  // std::cout << " SegmentedSortPairs: " << get_duration(tt1, tt2) * 1e3 << "ms" <<
  // std::endl;

  // copy first k distance
  getQueue()
      .submit([&](sycl::handler& h) {
        const int thread_num = input_num;
        const int const_width = target_num;
        const int k = k_correspondences_;
        int* sorted_indice_ptr = sorted_indice_memory_.ptr();

        h.parallel_for(thread_num, [=](auto i) {
          int start_index_from = i * const_width;
          int start_index_to = i * k;

          int* indice_ptr_from = sorted_indice_ptr + start_index_from;
          int* indice_ptr_to = k_indice_memory + start_index_to;

          for (int i = 0; i < k; ++i) {
            indice_ptr_to[i] = indice_ptr_from[i];
          }
        });
      })
      .wait();

#if 0
  // auto ttt1 = get_time_point();
  // sort first k distance
  e = getQueue().submit([&](sycl::handler &h) {

    const int thread_num = input_num;
    const int const_width = target_num;
    const int k = k_correspondences_;

    h.parallel_for(thread_num, [=](auto i) {
      int start_index = i*const_width;
      int query_index = i;

      float* distance_ptr = all_distance_memory + start_index;
      int * indice_ptr = all_indice_memory + start_index;

      float last_num = distance_ptr[k-1];
      indice_ptr[0] = 0; // start from 0
      for (int i=1; i<const_width; ++i) { // loop from 1

          float current_distance = distance_ptr[i];
          int   current_indice  = i; // i-th indice

          if (i >= k && current_distance >= last_num) {
              continue; // if current_distance is larger than k-th distance, and current indice is bigger than k, skip it
          }

          // insert sort
          int j = sycl::min(i, (k - 1));
          while (j > 0 && distance_ptr[j-1] > current_distance) {
              distance_ptr[j] = distance_ptr[j-1];
              indice_ptr[j] = indice_ptr[j-1];
              --j;
          }

          // Write done the current distance and indice
          distance_ptr[j]   = current_distance;
          indice_ptr[j] = current_indice;
          last_num = distance_ptr[k-1];
      }
    });
  });
  e.wait();

  // copy first k distance
  e = getQueue().submit([&](sycl::handler &h) {

    const int thread_num = input_num;
    const int const_width = target_num;
    const int k = k_correspondences_;

    h.parallel_for(thread_num, [=](auto i) {
      int start_index_from = i*const_width;
      int start_index_to = i*k;

      int * indice_ptr_from = all_indice_memory + start_index_from;
      int * indice_ptr_to = k_indice_memory + start_index_to;

      for (int i=0; i<k; ++i) {
        indice_ptr_to[i] = indice_ptr_from[i];
      }
    });
  });
  e.wait();
  // auto ttt2 = get_time_point();
  // std::cout << " ------------------------------ " << std::endl;
  // std::cout << " Original Insertion Sort: " << get_duration(ttt1, ttt2) * 1e3 << "ms" << std::endl;
#endif
}

template <typename PointSource, typename PointTarget, typename FeatureT>
void
SampleConsensusInitialAlignment<PointSource, PointTarget, FeatureT>::
    computeTransformation(PointCloudSource& output, const Eigen::Matrix4f& guess)
{
  // Some sanity checks first
  if (!input_features_) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR(
        "No source features were given! Call setSourceFeatures before aligning.\n");
    return;
  }
  if (!target_features_) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR(
        "No target features were given! Call setTargetFeatures before aligning.\n");
    return;
  }

  if (input_->size() != input_features_->size()) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR("The source points and source feature points need to be in a one-to-one "
              "relationship! Current input cloud sizes: %ld vs %ld.\n",
              input_->size(),
              input_features_->size());
    return;
  }

  if (target_->size() != target_features_->size()) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR("The target points and target feature points need to be in a one-to-one "
              "relationship! Current input cloud sizes: %ld vs %ld.\n",
              target_->size(),
              target_features_->size());
    return;
  }

  if (nr_samples_ <= 0) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR("Invalid number of samples  %d\n", nr_samples_);
    return;
  }

  if (k_correspondences_ <= 0) {
    PCL_ERROR("[pcl::%s::computeTransformation] ", getClassName().c_str());
    PCL_ERROR("Invalid number of correspondence randomness  %d\n", k_correspondences_);
    return;
  }

  if (!error_functor_)
    error_functor_.reset(new TruncatedError(static_cast<float>(corr_dist_threshold_)));

  pcl::Indices sample_indices(nr_samples_);
  pcl::Indices corresponding_indices(nr_samples_);
  PointCloudSource input_transformed;
  float lowest_error(0);

  final_transformation_ = guess;
  int i_iter = 0;
  converged_ = false;
  if (!guess.isApprox(Eigen::Matrix4f::Identity(), 0.01f)) {
    // If guess is not the Identity matrix we check it.
    transformPointCloud(*input_, input_transformed, final_transformation_);
    lowest_error =
        computeErrorMetric(input_transformed, static_cast<float>(corr_dist_threshold_));
    i_iter = 1;
  }

  // Optimization for this loop iteration.
  // Original:
  //    for (i:max_iterations) {
  //      1. select input sample indice;
  //      2. find the cloest feature points in target sample;
  //      3. estimation transformation matrix
  //      4. transform input cloud to input_transformed cloud
  //      5. Calculate align error between (target, input_transformed)
  //    }
  //
  // Optimized:
  //    1. Calculate call possible distance between (input_feature, target_feature), and
  //    sort first K out for each point
  //
  //    for (i:max_iterations) {
  //      2. select input sample indice;
  //      3. find the cloest feature points in distance_results(already calculated from
  //      step1);
  //      4. estimation transformation matrix
  //      5. transform input cloud to input_transformed cloud
  //      6. sum input_transformed into sum_input_transformed (sum_input_transformed +=
  //      input_transformed)
  //    }
  //
  //    7. Compute all error between (target, input_transformed) in one shoot.

  // OPTIMIZE step 1
  // Get Corresponding indice k_indice_memory_
  calculateAllDistanceAndSortK();

  // OPTIMIZE step 2~6
  std::vector<Eigen::Matrix<float, 4, 4>> total_transformation;
  PointCloudSource sum_input_transformed;
  for (int i = i_iter; i < max_iterations_; i++) {

    // Draw nr_samples_ random samples
    selectSamples(*input_, nr_samples_, min_sample_distance_, sample_indices);

    // Find corresponding features in the target cloud
    findSimilarFeatures(sample_indices, corresponding_indices, k_indice_memory_.ptr());

    // Estimate the transform from the samples to their corresponding points
    transformation_estimation_->estimateRigidTransformation(
        *input_, sample_indices, *target_, corresponding_indices, transformation_);

    // Transform the data and compute the error
    transformPointCloud(*input_, input_transformed, transformation_);

    total_transformation.push_back(transformation_);
    sum_input_transformed += input_transformed;
  }

  // OPTIMIZE step 7
  // compute error, 3-d kdtree k=1 nn search, is done by once.
  int individual_cloud_size = input_transformed.points.size();
  std::vector<float> error_results =
      computeErrorMetric(sum_input_transformed,
                         individual_cloud_size,
                         static_cast<float>(corr_dist_threshold_));

  // find the smallest error, best transformation matrix.
  int n = 0;
  for (; i_iter < max_iterations_; ++i_iter) {
    float error = error_results[n];

    // If the new error is lower, update the final transformation
    if (i_iter == 0 || error < lowest_error) {
      lowest_error = error;
      final_transformation_ = transformation_ = total_transformation[n];
      converged_ = true;
    }
    n++;
  }

  // Apply the final transformation
  transformPointCloud(*input_, output, final_transformation_);
}

} // namespace oneapi
} // namespace pcl

#define PCL_INSTANTIATE_SampleConsensusInitialAlignment(T, U, F)                       \
  template class PCL_EXPORTS pcl::oneapi::SampleConsensusInitialAlignment<T, U, F>;

#endif // #ifndef PCL_ONEAPI_REGISTRATION_IMPL_IA_RANSAC_HPP_
