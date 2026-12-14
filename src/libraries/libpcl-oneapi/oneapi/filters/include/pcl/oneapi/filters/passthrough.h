/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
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

#include <pcl/oneapi/filters/filter_indices.h>
#include <pcl/pcl_macros.h>
#include <pcl/type_traits.h>

#include <cfloat> // for FLT_MIN, FLT_MAX
#include <vector>

#define FIELD_IDX_X 0U
#define FIELD_IDX_Y 1U
#define FIELD_IDX_Z 2U

namespace pcl {
namespace oneapi {
/** \brief @b PassThrough passes points in a cloud based on constraints for one
 * particular field of the point type.
 * \details Iterates through the entire input once, automatically filtering non-finite
 * points and the points outside the interval specified by setFilterLimits(), which
 * applies only to the field specified by setFilterFieldName(). <br><br> Usage example:
 * \code
 * pcl::PassThrough<PointType> ptfilter (true); // Initializing with true will allow us
 * to extract the removed indices ptfilter.setInputCloud (cloud_in);
 * ptfilter.setFilterFieldName ("x");
 * ptfilter.setFilterLimits (0.0, 1000.0);
 * ptfilter.filter (*indices_x);
 * // The indices_x array indexes all points of cloud_in that have x between 0.0 and
 * 1000.0 indices_rem = ptfilter.getRemovedIndices ();
 * // The indices_rem array indexes all points of cloud_in that have x smaller than 0.0
 * or larger than 1000.0
 * // and also indexes all non-finite points of cloud_in
 * ptfilter.setIndices (indices_x);
 * ptfilter.setFilterFieldName ("z");
 * ptfilter.setFilterLimits (-10.0, 10.0);
 * ptfilter.setNegative (true);
 * ptfilter.filter (*indices_xz);
 * // The indices_xz array indexes all points of cloud_in that have x between 0.0 and
 * 1000.0 and z larger than 10.0 or smaller than -10.0 ptfilter.setIndices (indices_xz);
 * ptfilter.setFilterFieldName ("intensity");
 * ptfilter.setFilterLimits (FLT_MIN, 0.5);
 * ptfilter.setNegative (false);
 * ptfilter.filter (*cloud_out);
 * // The resulting cloud_out contains all points of cloud_in that are finite and have:
 * // x between 0.0 and 1000.0, z larger than 10.0 or smaller than -10.0 and intensity
 * smaller than 0.5.
 * \endcode
 * \author Radu Bogdan Rusu
 * \ingroup filters
 */
template <typename PointT>
class PassThrough : public FilterIndices<PointT> {
protected:
  using PointCloud = typename FilterIndices<PointT>::PointCloud;
  using PointCloudPtr = typename PointCloud::Ptr;
  using PointCloudConstPtr = typename PointCloud::ConstPtr;
  using PointCloudDev = typename FilterIndices<PointT>::PointCloudDev;
  using PointCloudDevPtr = typename PointCloudDev::Ptr;
  using FieldList = typename pcl::traits::fieldList<PointT>::type;

public:
  using Ptr = shared_ptr<PassThrough<PointT>>;
  using ConstPtr = shared_ptr<const PassThrough<PointT>>;

  /** \brief Constructor.
   * \param[in] extract_removed_indices Set to true if you want to be able to extract
   * the indices of points being removed (default = false).
   */
  PassThrough(bool extract_removed_indices = false)
  : FilterIndices<PointT>(extract_removed_indices)
  , filter_field_name_("")
  , filter_field_idx_(0)
  , filter_limit_min_(FLT_MIN)
  , filter_limit_max_(FLT_MAX)
  {
    filter_name_ = "PassThrough";
  }

  /** \brief Provide the name of the field to be used for filtering data.
   * \details In conjunction with setFilterLimits(), points having values outside this
   * interval for this field will be discarded.
   * \param[in] field_name The name of the field that will be used for filtering.
   */
  inline void
  setFilterFieldName(const std::string& field_name)
  {
    filter_field_name_ = field_name;
    if (filter_field_name_ == "x") {
      filter_field_idx_ = FIELD_IDX_X;
    }
    else if (filter_field_name_ == "y") {
      filter_field_idx_ = FIELD_IDX_Y;
    }
    else if (filter_field_name_ == "z") {
      filter_field_idx_ = FIELD_IDX_Z;
    }
  }

  /** \brief Retrieve the name of the field to be used for filtering data.
   * \return The name of the field that will be used for filtering.
   */
  inline std::string const
  getFilterFieldName() const
  {
    return (filter_field_name_);
  }

  /** \brief Set the numerical limits for the field for filtering data.
   * \details In conjunction with setFilterFieldName(), points having values outside
   * this interval for this field will be discarded.
   * \param[in] limit_min The minimum allowed field value (default = FLT_MIN).
   * \param[in] limit_max The maximum allowed field value (default = FLT_MAX).
   */
  inline void
  setFilterLimits(const float& limit_min, const float& limit_max)
  {
    filter_limit_min_ = limit_min;
    filter_limit_max_ = limit_max;
  }

  /** \brief Get the numerical limits for the field for filtering data.
   * \param[out] limit_min The minimum allowed field value (default = FLT_MIN).
   * \param[out] limit_max The maximum allowed field value (default = FLT_MAX).
   */
  inline void
  getFilterLimits(float& limit_min, float& limit_max) const
  {
    limit_min = filter_limit_min_;
    limit_max = filter_limit_max_;
  }

  /** \brief Set to true if we want to return the data outside the interval specified by
   * setFilterLimits (min, max) Default: false.
   * \warning This method will be removed in the future. Use setNegative() instead.
   * \param[in] limit_negative return data inside the interval (false) or outside (true)
   */
  inline void
  setFilterLimitsNegative(const bool limit_negative)
  {
    negative_ = limit_negative;
  }

  /** \brief Get whether the data outside the interval (min/max) is to be returned
   * (true) or inside (false).
   * \warning This method will be removed in the future. Use getNegative() instead.
   * \param[out] limit_negative true if data \b outside the interval [min; max] is to be
   * returned, false otherwise
   */
  inline void
  getFilterLimitsNegative(bool& limit_negative) const
  {
    limit_negative = negative_;
  }

  /** \brief Get whether the data outside the interval (min/max) is to be returned
   * (true) or inside (false).
   * \warning This method will be removed in the future. Use getNegative() instead.
   * \return true if data \b outside the interval [min; max] is to be returned, false
   * otherwise
   */
  inline bool
  getFilterLimitsNegative() const
  {
    return (negative_);
  }

  /** \brief Asynchronously filter into a device-resident PointCloudDev without waiting
   * for the final output copy to complete.
   * \param[out] output the resultant filtered point cloud
   * \param[in] deps optional SYCL events that must complete before filtering starts
   * \return SYCL event representing completion of writing \a output
   */
  sycl::event
  filterAsync(PointCloudDev& output, const std::vector<sycl::event>& deps = {});

protected:
  using PCLBase<PointT>::input_;
  using PCLBase<PointT>::indices_;
  using Filter<PointT>::filter_name_;
  using Filter<PointT>::getClassName;
  using Filter<PointT>::initCompute;
  using Filter<PointT>::deinitCompute;
  using Filter<PointT>::validateInputQueueContext;
  using FilterIndices<PointT>::negative_;
  using FilterIndices<PointT>::extract_removed_indices_;
  using FilterIndices<PointT>::removed_indices_;

  /** \brief Filtered results are indexed by an indices array.
   * \param[out] indices The resultant indices.
   */
  void
  applyFilter(IndicesDev& indices) override
  {}

  // /** \brief Filtered results are indexed by an indices array.
  // * \param[out] indices The resultant indices.
  // */
  // void
  // applyFilterIndices (Indices &indices);

  /** \brief Downsample a Point Cloud using a voxelized grid approach
   * \param[out] output the resultant point cloud message
   */
  void
  applyFilter(PointCloudDev& output) override;

  sycl::event
  applyFilterAsync(PointCloudDev& output, const std::vector<sycl::event>& deps);

private:
  /** \brief The name of the field that will be used for filtering. */
  std::string filter_field_name_;
  std::uint8_t filter_field_idx_;

  /** \brief The minimum allowed field value (default = FLT_MIN). */
  float filter_limit_min_;

  /** \brief The maximum allowed field value (default = FLT_MIN). */
  float filter_limit_max_;

  /** \brief Reusable device scratch buffers so async output copies remain valid. */
  pcl::oneapi::DeviceArray<PointT> tmp_points_;
  pcl::oneapi::DeviceArray<int> sum_buf_;
};

} // namespace oneapi
} // namespace pcl

#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/filters/impl/passthrough.hpp>
#endif
