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
 * $Id$
 *
 */

#pragma once

#include <pcl/oneapi/pcl_base.h>

namespace pcl {
namespace oneapi {
template <typename PointT>
class PointCloud;

/** \brief @b CloudSurfaceProcessing represents the base class for algorithms that takes
 * a point cloud as input and produces a new output cloud that has been modified towards
 * a better surface representation. These types of algorithms include surface smoothing,
 * hole filling, cloud upsampling etc.
 *
 * \author Alexandru E. Ichim
 * \ingroup surface
 */
template <typename PointInT, typename PointOutT>
class CloudSurfaceProcessing : public PCLBase<PointInT> {
public:
  typedef shared_ptr<CloudSurfaceProcessing<PointInT, PointOutT>> Ptr;
  typedef shared_ptr<const CloudSurfaceProcessing<PointInT, PointOutT>> ConstPtr;

  using PCLBase<PointInT>::input_;
  using PCLBase<PointInT>::indices_;
  using PCLBase<PointInT>::initCompute;
  using PCLBase<PointInT>::deinitCompute;

public:
  /** \brief Constructor. */
  CloudSurfaceProcessing() : PCLBase<PointInT>() {};

  /** \brief Empty destructor */
  ~CloudSurfaceProcessing() {}

  /** \brief Process the input cloud and store the results
   * \param[out] output the cloud where the results will be stored
   */
  virtual void
  process(pcl::PointCloud<PointOutT>& output);

protected:
  /** \brief Abstract cloud processing method */
  virtual void
  performProcessing(pcl::PointCloud<PointOutT>& output) = 0;
};
} // namespace oneapi
} // namespace pcl

#include "pcl/oneapi/surface/impl/processing.hpp"
