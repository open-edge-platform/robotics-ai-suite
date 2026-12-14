/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2011, Willow Garage, Inc.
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

#pragma once

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/pcl_base.h>
#include <pcl/oneapi/PointIndices.h>

#include <stdexcept>

namespace pcl {
namespace oneapi {
/** \brief Removes points with x, y, or z equal to NaN
 * \param[in] cloud_in the input point cloud
 * \param[out] cloud_out the output point cloud
 * \param[out] index the mapping (ordered): cloud_out[i] = cloud_in[index[i]]
 * \note The density of the point cloud is lost.
 * \note Can be called with cloud_in == cloud_out
 * \ingroup filters
 */
template <typename PointT>
void
removeNaNFromPointCloud(const pcl::PointCloud<PointT>& cloud_in,
                        pcl::PointCloud<PointT>& cloud_out,
                        Indices& index);

/** \brief Removes points that have their normals invalid (i.e., equal to NaN)
 * \param[in] cloud_in the input point cloud
 * \param[out] cloud_out the output point cloud
 * \param[out] index the mapping (ordered): cloud_out[i] = cloud_in[index[i]]
 * \note The density of the point cloud is lost.
 * \note Can be called with cloud_in == cloud_out
 * \ingroup filters
 */
template <typename PointT>
void
removeNaNNormalsFromPointCloud(const pcl::PointCloud<PointT>& cloud_in,
                               pcl::PointCloud<PointT>& cloud_out,
                               Indices& index);

////////////////////////////////////////////////////////////////////////////////////////////
/** \brief Filter represents the base filter class. All filters must inherit from this
 * interface.
 * \author Radu B. Rusu
 * \ingroup filters
 */
template <typename PointT>
class Filter : public PCLBase<PointT> {
public:
  using Ptr = shared_ptr<Filter<PointT>>;
  using ConstPtr = shared_ptr<const Filter<PointT>>;

  using PointCloud = pcl::PointCloud<PointT>;
  using PointCloudPtr = typename PointCloud::Ptr;
  using PointCloudConstPtr = typename PointCloud::ConstPtr;

  using PointCloudDev = typename PCLBase<PointT>::PointCloudDev;
  /** \brief Empty constructor.
   * \param[in] extract_removed_indices set to true if the filtered data indices should
   * be saved in a separate list. Default: false.
   */
  Filter(bool extract_removed_indices = false)
  : removed_indices_(new IndicesDev)
  , extract_removed_indices_(extract_removed_indices)
  , queue_(nullptr)
  {}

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

  using PCLBase<PointT>::setInputCloud;

  void
  setInputCloud(const PointCloudConstPtr& cloud) override
  {
    input_ = std::make_shared<PointCloudDev>(cloud, &getQueue());
  }

  /** \brief Get the point indices being removed */
  inline IndicesConstPtr const
  getRemovedIndices() const
  {
    IndicesPtr removed_indices_ext =
        std::make_shared<Indices>(removed_indices_->size());
    removed_indices_->download(removed_indices_ext->data());
    return (removed_indices_ext);
  }

  /** \brief Get the point indices being removed
   * \param[out] pi the resultant point indices that have been removed
   */
  inline void
  getRemovedIndices(PointIndicesDev& pi)
  {
    pi.indices = *removed_indices_;
  }

  /** \brief Calls the filtering method and returns the filtered dataset in output.
   * \param[out] output the resultant filtered point cloud dataset
   */
  inline void
  filter(PointCloud& output)
  {
    if (!initCompute())
      return;

    validateInputQueueContext();

    PointCloudDev output_dev;
    filter(output_dev);
    output.resize(output_dev.size());
    output.width = output_dev.width;
    output.height = output_dev.height;
    output.is_dense = output_dev.is_dense;
    output.header = output_dev.header;
    output.sensor_origin_ = output_dev.sensor_origin_;
    output.sensor_orientation_ = output_dev.sensor_orientation_;
    output_dev.points.download(output.data());

    deinitCompute();
  }

  /** \brief Calls the filtering method and returns the filtered dataset in DeviceArray
   * output.
   * \param[out] output the resultant filtered point cloud dataset
   */
  inline void
  filter(PointCloudDev& output)
  {
    if (!initCompute())
      return;

    validateInputQueueContext();

    if (input_.get() == &output) // cloud_in = cloud_out
    {
      PointCloudDev output_temp;
      applyFilter(output_temp);
      output_temp.header = input_->header;
      output_temp.sensor_origin_ = input_->sensor_origin_;
      output_temp.sensor_orientation_ = input_->sensor_orientation_;
      output = output_temp;
    }
    else {
      output.header = input_->header;
      output.sensor_origin_ = input_->sensor_origin_;
      output.sensor_orientation_ = input_->sensor_orientation_;
      applyFilter(output);
    }

    deinitCompute();
  }

protected:
  using PCLBase<PointT>::indices_;
  using PCLBase<PointT>::input_;

  using PCLBase<PointT>::initCompute;
  using PCLBase<PointT>::deinitCompute;

  /** \brief Indices of the points that are removed */
  IndicesDevPtr removed_indices_;

  /** \brief The filter name. */
  std::string filter_name_;

  /** \brief Set to true if we want to return the indices of the removed points. */
  bool extract_removed_indices_;

  /** \brief Non-owning caller queue, or the default queue when unset. */
  sycl::queue* queue_;

  /** \brief Abstract filter method.
   *
   * The implementation needs to set output.{points, width, height, is_dense}.
   *
   * \param[out] output the resultant filtered point cloud
   */
  virtual void
  applyFilter(PointCloudDev& output) = 0;

  /** \brief Get a string representation of the name of this class. */
  inline const std::string&
  getClassName() const
  {
    return (filter_name_);
  }

  inline void
  validateInputQueueContext() const
  {
    if (input_ && input_->points.getQueue().get_context() != getQueue().get_context())
      throw std::invalid_argument(
          "The input cloud and filter queue must share a SYCL context");
  }
};

////////////////////////////////////////////////////////////////////////////////////////////
/** \brief Filter represents the base filter class. All filters must inherit from this
 * interface.
 * \author Radu B. Rusu
 * \ingroup filters
 */
template <>
class PCL_EXPORTS
    Filter<pcl::oneapi::PCLPointCloud2> : public PCLBase<pcl::oneapi::PCLPointCloud2> {
public:
  using Ptr = shared_ptr<Filter<pcl::oneapi::PCLPointCloud2>>;
  using ConstPtr = shared_ptr<const Filter<pcl::oneapi::PCLPointCloud2>>;

  using PCLPointCloud2 = pcl::oneapi::PCLPointCloud2;
  using PCLPointCloud2Ptr = PCLPointCloud2::Ptr;
  using PCLPointCloud2ConstPtr = PCLPointCloud2::ConstPtr;

  /** \brief Empty constructor.
   * \param[in] extract_removed_indices set to true if the filtered data indices should
   * be saved in a separate list. Default: false.
   */
  Filter(bool extract_removed_indices = false)
  : removed_indices_(std::make_shared<IndicesDev>())
  , extract_removed_indices_(extract_removed_indices)
  {}

  /** \brief Get the point indices being removed */
  inline IndicesConstPtr const
  getRemovedIndices() const
  {
    IndicesPtr removed_indices_ext =
        std::make_shared<Indices>(removed_indices_->size());
    removed_indices_->download(removed_indices_ext->data());
    return (removed_indices_ext);
  }

  /** \brief Get the point indices being removed
   * \param[out] pi the resultant point indices that have been removed
   */
  inline void
  getRemovedIndices(PointIndicesDev& pi)
  {
    pi.indices = *removed_indices_;
  }

  /** \brief Calls the filtering method and returns the filtered dataset in output.
   * \param[out] output the resultant filtered point cloud dataset
   */
  void
  filter(PCLPointCloud2& output);

protected:
  /** \brief Indices of the points that are removed */
  IndicesDevPtr removed_indices_;

  /** \brief Set to true if we want to return the indices of the removed points. */
  bool extract_removed_indices_;

  /** \brief The filter name. */
  std::string filter_name_;

  /** \brief Abstract filter method.
   *
   * The implementation needs to set output.{data, row_step, point_step, width, height,
   * is_dense}.
   *
   * \param[out] output the resultant filtered point cloud
   */
  virtual void
  applyFilter(PCLPointCloud2& output) = 0;

  /** \brief Get a string representation of the name of this class. */
  inline const std::string&
  getClassName() const
  {
    return (filter_name_);
  }
};
} // namespace oneapi
} // namespace pcl
#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/filters/impl/filter.hpp>
#endif
