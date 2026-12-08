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

// PCL includes
#include <pcl/kdtree/kdtree.h>
#include <pcl/surface/reconstruction.h>

#include <Eigen/Geometry> // for cross

#include <fstream>

namespace pcl {
struct PolygonMesh;

template <typename...>
struct PointNormalExt;

template <typename PointInT>
struct PointNormalExt<PointInT> {
  PointInT pt;
  inline bool
  operator<(const PointNormalExt& rhs) const
  {
    return std::tie(pt.x, pt.y, pt.z) < std::tie(rhs.pt.x, rhs.pt.y, rhs.pt.z);
  }
};
/** \brief GreedyProjectionTriangulation is an implementation of a greedy triangulation
 * algorithm for 3D points based on local 2D projections. It assumes locally smooth
 * surfaces and relatively smooth transitions between areas with different point
 * densities.
 * \author Zoltan Csaba Marton
 * \ingroup surface
 */
template <typename PointInT>
class GreedyProjectionTriangulationOMP : public MeshConstruction<PointInT> {
public:
  using Ptr = shared_ptr<GreedyProjectionTriangulationOMP<PointInT>>;
  using ConstPtr = shared_ptr<const GreedyProjectionTriangulationOMP<PointInT>>;

  using MeshConstruction<PointInT>::tree_;
  using MeshConstruction<PointInT>::input_;
  using MeshConstruction<PointInT>::indices_;

  using KdTree = pcl::KdTree<PointInT>;
  using KdTreePtr = typename KdTree::Ptr;

  using PointCloudIn = pcl::PointCloud<PointInT>;
  using PointCloudInPtr = typename PointCloudIn::Ptr;
  using PointCloudInConstPtr = typename PointCloudIn::ConstPtr;

  enum GP3Type {
    NONE = -1, // not-defined
    FREE = 0,
    FRINGE = 1,
    BOUNDARY = 2,
    COMPLETED = 3
  };

  struct Link {
    Link(int a, int b)
    {
      left = a;
      right = b;
    }
    int left;
    int right;
  };

  struct PointXYZExt : pcl::PointXYZ {
    inline bool
    operator==(const PointXYZExt& rhs) const
    {
      return ((x == rhs.x) && (y == rhs.y) && (z == rhs.z));
    }
    inline bool
    operator<(const PointXYZExt& rhs) const
    {
      return std::tie(x, y, z) < std::tie(rhs.x, rhs.y, rhs.z);
    }
  };

  struct Vertices {
    int x;
    int y;
    int z;

    inline bool
    operator==(const Vertices& rhs) const
    {
      return ((x == rhs.x) && (y == rhs.y) && (z == rhs.z));
    }
    inline bool
    operator<(const Vertices& rhs) const
    {
      return std::tie(x, y, z) < std::tie(rhs.x, rhs.y, rhs.z);
    }
  };

  /** \brief Empty constructor. */
  GreedyProjectionTriangulationOMP()
  : mu_(0)
  , search_radius_(0)
  , // must be set by user
  nnn_(100)
  , minimum_angle_(M_PI / 18)
  , // 10 degrees
  maximum_angle_(2 * M_PI / 3)
  , // 120 degrees
  eps_angle_(M_PI / 4)
  , // 45 degrees,
  consistent_(false)
  , consistent_ordering_(false)
  , threads_(1)
  , overlapPercentage_(0.02)
  , cleanDuplicate_(false) {};

  /** \brief Set the multiplier of the nearest neighbor distance to obtain the final
   * search radius for each point (this will make the algorithm adapt to different point
   * densities in the cloud).
   * \param[in] mu the multiplier
   */
  inline void
  setMu(double mu)
  {
    mu_ = mu;
  }

  /** \brief Get the nearest neighbor distance multiplier. */
  inline double
  getMu() const
  {
    return (mu_);
  }

  /** \brief Set the maximum number of nearest neighbors to be searched for.
   * \param[in] nnn the maximum number of nearest neighbors
   */
  inline void
  setMaximumNearestNeighbors(int nnn)
  {
    nnn_ = nnn;
  }

  /** \brief Get the maximum number of nearest neighbors to be searched for. */
  inline int
  getMaximumNearestNeighbors() const
  {
    return (nnn_);
  }

  /** \brief Set the sphere radius that is to be used for determining the k-nearest
   * neighbors used for triangulating.
   * \param[in] radius the sphere radius that is to contain all k-nearest neighbors
   * \note This distance limits the maximum edge length!
   */
  inline void
  setSearchRadius(double radius)
  {
    search_radius_ = radius;
  }

  /** \brief Get the sphere radius used for determining the k-nearest neighbors. */
  inline double
  getSearchRadius() const
  {
    return (search_radius_);
  }

  /** \brief Set the minimum angle each triangle should have.
   * \param[in] minimum_angle the minimum angle each triangle should have
   * \note As this is a greedy approach, this will have to be violated from time to time
   */
  inline void
  setMinimumAngle(double minimum_angle)
  {
    minimum_angle_ = minimum_angle;
  }

  /** \brief Get the parameter for distance based weighting of neighbors. */
  inline double
  getMinimumAngle() const
  {
    return (minimum_angle_);
  }

  /** \brief Set the maximum angle each triangle can have.
   * \param[in] maximum_angle the maximum angle each triangle can have
   * \note For best results, its value should be around 120 degrees
   */
  inline void
  setMaximumAngle(double maximum_angle)
  {
    maximum_angle_ = maximum_angle;
  }

  /** \brief Get the parameter for distance based weighting of neighbors. */
  inline double
  getMaximumAngle() const
  {
    return (maximum_angle_);
  }

  /** \brief Don't consider points for triangulation if their normal deviates more than
   * this value from the query point's normal.
   * \param[in] eps_angle maximum surface angle
   * \note As normal estimation methods usually give smooth transitions at sharp edges,
   * this ensures correct triangulation by avoiding connecting points from one side to
   * points from the other through forcing the use of the edge points.
   */
  inline void
  setMaximumSurfaceAngle(double eps_angle)
  {
    eps_angle_ = eps_angle;
  }

  /** \brief Get the maximum surface angle. */
  inline double
  getMaximumSurfaceAngle() const
  {
    return (eps_angle_);
  }

  /** \brief Set the flag if the input normals are oriented consistently.
   * \param[in] consistent set it to true if the normals are consistently oriented
   */
  inline void
  setNormalConsistency(bool consistent)
  {
    consistent_ = consistent;
  }

  /** \brief Get the flag for consistently oriented normals. */
  inline bool
  getNormalConsistency() const
  {
    return (consistent_);
  }

  /** \brief Set the flag to order the resulting triangle vertices consistently
   * (positive direction around normal).
   * @note Assumes consistently oriented normals (towards the viewpoint) -- see
   * setNormalConsistency ()
   * \param[in] consistent_ordering set it to true if triangle vertices should be
   * ordered consistently
   */
  inline void
  setConsistentVertexOrdering(bool consistent_ordering)
  {
    consistent_ordering_ = consistent_ordering;
  }

  /** \brief Get the flag signaling consistently ordered triangle vertices. */
  inline bool
  getConsistentVertexOrdering() const
  {
    return (consistent_ordering_);
  }

  /** \brief Set the maximum number of threads to use
   * \param threads the maximum number of hardware threads to use (0 sets the value to
   * 1)
   */
  inline void
  setNumberOfThreads(unsigned int threads = 1)
  {
    if (threads > 0)
      threads_ = threads;
    else
      PCL_ERROR("[pcl::%s::setNumberofThreads must be greater than 0!\n",
                getClassName().c_str());
  }

  inline void
  setBlockOverlapPercentage(double percentage = 0.01)
  {
    if (percentage > 0.0)
      overlapPercentage_ = percentage;
    else
      PCL_ERROR("[pcl::%s::setBlockOverlapPercentage must be greater than 0!\n",
                getClassName().c_str());
  }

  inline void
  setRemoveDuplicateMesh(bool clear)
  {
    cleanDuplicate_ = clear;
  }

protected:
  /** \brief The nearest neighbor distance multiplier to obtain the final search radius.
   */
  double mu_;

  /** \brief The nearest neighbors search radius for each point and the maximum edge
   * length. */
  double search_radius_;

  /** \brief The maximum number of nearest neighbors accepted by searching. */
  int nnn_;

  /** \brief The preferred minimum angle for the triangles. */
  double minimum_angle_;

  /** \brief The maximum angle for the triangles. */
  double maximum_angle_;

  /** \brief Maximum surface angle. */
  double eps_angle_;

  /** \brief Set this to true if the normals of the input are consistently oriented. */
  bool consistent_;

  /** \brief Set this to true if the output triangle vertices should be consistently
   * oriented. */
  bool consistent_ordering_;

private:
  // Variables made global to decrease the number of parameters to helper functions

  /** \brief Temporary variable to store a triangle (as a set of point indices) **/
  pcl::Vertices triangle_;

  /** \brief Flag to set if the next neighbor was already connected in the previous
   * step. To avoid inconsistency it should not be connected again.
   */
  bool already_connected_;

  /** \brief The maximum number of threads the scheduler should use. */
  unsigned int threads_;

  /** \brief The percentage of overlap between two blocks */
  double overlapPercentage_;

  /** \brief Remove duplicate points and triangles */
  bool cleanDuplicate_;

  /** \brief The actual surface reconstruction method.
   * \param[out] output the resultant polygonal mesh
   */
  void
  performReconstruction(pcl::PolygonMesh& output) override;

  void
  performReconstruction(std::vector<pcl::Vertices>& polygons) override
  {
    PCL_ERROR("[pcl::%s::peformReconstruction] not implemented.\n",
              getClassName().c_str());
    polygons.clear();
  }

  /** \brief Compute surface reconstruction based on block to allow multiple threads
   * perform concurrently. */
  void
  computeBlockGreedyProjection(const std::pair<double, double>& segment,
                               pcl::PolygonMesh& triangles);

  /** \brief Compute surface reconstruction based on block boundary to allow multiple
   * threads perform concurrently. */
  void
  computeBoundaryBlockGreedyProjection(const std::pair<double, double>& segment,
                                       pcl::PolygonMesh& triangles);

  /** \brief Remove duplication of point cloud and polygons in the mesh   */
  void
  meshCleanup(pcl::PolygonMesh& output);

  /** \brief Remove duplication of polygons for the main mesh and boundary mesh  */
  void
  removeBoundaryPolygons(pcl::PolygonMesh& output, pcl::PolygonMesh& boundary);

  /** \brief Class get name method. */
  std::string
  getClassName() const override
  {
    return ("GreedyProjectionTriangulationOMP");
  }
};

} // namespace pcl

#ifdef PCL_NO_PRECOMPILE
#include <pcl/oneapi/surface_omp/impl/gp3.hpp>
#endif
