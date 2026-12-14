/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2010, Willow Garage, Inc.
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

#ifndef PCL_SURFACE_OMP_IMPL_GP3_H_
#define PCL_SURFACE_OMP_IMPL_GP3_H_

#include <pcl/common/common.h>
#include <pcl/oneapi/surface_omp/gp3.h>
#include <pcl/surface/gp3.h>
#include <pcl/conversions.h>

#include <tbb/tbb.h>

#include <map>
#include <unordered_set>

/////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT>
void
pcl::GreedyProjectionTriangulationOMP<PointInT>::performReconstruction(
    pcl::PolygonMesh& output)
{
  output.polygons.clear();
  output.polygons.reserve(2 *
                          indices_->size()); /// NOTE: usually the number of triangles
                                             /// is around twice the number of vertices

  PointInT minPt, maxPt;

  pcl::getMinMax3D(*input_, minPt, maxPt);

  double blockRange = (maxPt.x - minPt.x) / (double)(threads_);

  double overlapRange = blockRange * overlapPercentage_;

  std::vector<double> rangesVec;
  std::vector<std::pair<double, double>> blocksVec;

  for (int i = 0; i < threads_ + 1; i++) {
    rangesVec.push_back(minPt.x + blockRange * i);
  }

  // For each thread, it handles only one blocks based on blocksVec x coordinate
  for (int i = 0; i < threads_; i++) {
    blocksVec.push_back(std::make_pair(rangesVec.at(i), rangesVec.at(i + 1)));
  }

  std::vector<std::pair<double, double>> boundaryVec;

  // For each thread, it handles only one boundary blocks based on blocksVec x
  // coordinate
  for (int i = 1; i < threads_; i++) {
    boundaryVec.push_back(
        std::make_pair(rangesVec.at(i) - overlapRange, rangesVec.at(i) + overlapRange));
  }

  std::vector<int> boundary_triangle_order;

  // create a pattern to access boundary block triangle for each block
  // example pattern like 0 0 0 1 1 2 2
  for (int i = 0; i < threads_ - 1; i++) {
    if ((i == 0) || (i == threads_ - 1))
      boundary_triangle_order.push_back(i);
    boundary_triangle_order.push_back(i);
    boundary_triangle_order.push_back(i);
  }

  std::vector<pcl::PolygonMesh> triangles(threads_);
  std::vector<pcl::PolygonMesh> boundary_triangles(threads_ - 1);

  tbb::parallel_for(
      tbb::blocked_range<size_t>(0, triangles.size()),
      [&](const tbb::blocked_range<size_t>& range) {
        for (size_t blk = range.begin(); blk < range.end(); ++blk) {
          computeBlockGreedyProjection(blocksVec.at(blk), triangles.at(blk));
          if (blk < boundary_triangles.size())
            computeBoundaryBlockGreedyProjection(boundaryVec.at(blk),
                                                 boundary_triangles.at(blk));

          pcl::PolygonMesh triangle_blk;

          triangle_blk = boundary_triangles.at(boundary_triangle_order.at(blk * 2));

          if ((blk != 0) && (blk != (threads_ - 1))) {
            // combine both triangles_gap
            triangle_blk +=
                boundary_triangles.at(boundary_triangle_order.at(blk * 2 + 1));
          }
          removeBoundaryPolygons(triangles.at(blk), triangle_blk);

          if (blk < boundary_triangles.size())
            triangles.at(blk) += boundary_triangles.at(blk);
        }
      });

  for (int blk = 0; blk < threads_; blk++) {
    output += triangles.at(blk);
  }

  if (cleanDuplicate_)
    meshCleanup(output);
}

/////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT>
void
pcl::GreedyProjectionTriangulationOMP<PointInT>::computeBlockGreedyProjection(
    const std::pair<double, double>& segment, pcl::PolygonMesh& triangles)
{
  typename pcl::PointCloud<PointInT>::Ptr partial_cloud(
      new pcl::PointCloud<PointInT>());

  partial_cloud->points.reserve((*input_).size() / threads_);

  for (int pt = 0; pt < (*input_).size(); pt++) {
    if ((input_->points[pt].x >= segment.first) &&
        (input_->points[pt].x < segment.second)) {
      partial_cloud->push_back(input_->points[pt]);
    }
  }

  typename pcl::search::KdTree<PointInT>::Ptr tree(new pcl::search::KdTree<PointInT>);

  pcl::GreedyProjectionTriangulation<PointInT> gp3;

  gp3.setInputCloud(partial_cloud);
  gp3.setSearchMethod(tree);
  gp3.setSearchRadius(search_radius_);
  gp3.setMu(mu_);
  gp3.setMaximumNearestNeighbors(nnn_);
  gp3.setMaximumSurfaceAngle(eps_angle_);
  gp3.setMinimumAngle(minimum_angle_);
  gp3.setMaximumAngle(maximum_angle_);
  gp3.setNormalConsistency(consistent_);
  gp3.setConsistentVertexOrdering(consistent_ordering_);

  gp3.reconstruct(triangles);
}

/////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT>
void
pcl::GreedyProjectionTriangulationOMP<PointInT>::computeBoundaryBlockGreedyProjection(
    const std::pair<double, double>& segment, pcl::PolygonMesh& triangles)
{
  typename pcl::PointCloud<PointInT>::Ptr partial_cloud(
      new pcl::PointCloud<PointInT>());

  pcl::Indices partial_indices;

  partial_cloud->points.reserve((*input_).size() / threads_ * overlapPercentage_);
  partial_indices.reserve((*input_).size() / threads_ * overlapPercentage_);

  for (int pt = 0; pt < (*input_).size(); pt++) {
    if ((input_->points[pt].x >= segment.first) &&
        (input_->points[pt].x <= segment.second)) {
      partial_cloud->push_back(input_->points[pt]);
      partial_indices.push_back(pt);
    }
  }

  if (partial_indices.size() == 0) {
    PCL_ERROR("[pcl::%s::performReconstruction] Reconstruction failed.  Overlap "
              "percentage is too low: %f\n",
              getClassName().c_str(),
              overlapPercentage_);
    return;
  }

  /* We may have sufficient overlap for this, so no need to search for nnn_; */
  const int K = nnn_ / 2;

  std::vector<int> pointIdxKNNSearch(K);
  std::vector<float> pointKNNSquaredDistance(K);

  pcl::Indices knnSearchIndex;

  for (int pt = 0; pt < (*partial_cloud).size(); pt++) {
    tree_->nearestKSearch(
        partial_cloud->points[pt], K, pointIdxKNNSearch, pointKNNSquaredDistance);
    knnSearchIndex.insert(
        knnSearchIndex.end(), pointIdxKNNSearch.begin(), pointIdxKNNSearch.end());
  }

  partial_indices.insert(
      partial_indices.end(), knnSearchIndex.begin(), knnSearchIndex.end());

  // std::sort(partial_indices.begin(), partial_indices.end());
  tbb::parallel_sort(partial_indices.begin(), partial_indices.end());

  partial_indices.erase(std::unique(partial_indices.begin(), partial_indices.end()),
                        partial_indices.end());

  typename pcl::PointCloud<PointInT>::Ptr new_cloud(new pcl::PointCloud<PointInT>());

  new_cloud->points.reserve(partial_indices.size());

  for (int pt = 0; pt < partial_indices.size(); pt++) {
    new_cloud->emplace_back(input_->points[partial_indices.at(pt)]);
  }

  typename pcl::search::KdTree<PointInT>::Ptr gp3_tree(
      new pcl::search::KdTree<PointInT>);

  pcl::GreedyProjectionTriangulation<PointInT> gp3;

  gp3.setInputCloud(new_cloud);
  gp3.setSearchMethod(gp3_tree);
  gp3.setSearchRadius(search_radius_);
  gp3.setMu(mu_);
  gp3.setMaximumNearestNeighbors(nnn_);
  gp3.setMaximumSurfaceAngle(eps_angle_);
  gp3.setMinimumAngle(minimum_angle_);
  gp3.setMaximumAngle(maximum_angle_);
  gp3.setNormalConsistency(consistent_);
  gp3.setConsistentVertexOrdering(consistent_ordering_);

  gp3.reconstruct(triangles);
}

/////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT>
void
pcl::GreedyProjectionTriangulationOMP<PointInT>::removeBoundaryPolygons(
    pcl::PolygonMesh& input, pcl::PolygonMesh& boundary)
{
  std::vector<PointXYZExt> src_cloud;
  src_cloud.reserve(input.cloud.width);

  int point_step = input.cloud.point_step;

  auto input_elem = input.cloud.data;
  for (int pt = 0; pt < input.cloud.width; pt++) {
    PointXYZExt vtx;

    int pt_step = point_step * pt;

    vtx.x = *reinterpret_cast<const float*>(&input_elem[pt_step]);
    vtx.y = *reinterpret_cast<const float*>(&input_elem[pt_step + 4]);
    vtx.z = *reinterpret_cast<const float*>(&input_elem[pt_step + 8]);

    src_cloud.emplace_back(vtx);
  }

  auto extra_elem = boundary.cloud.data;
  std::unordered_set<int> duplicate_index;

  for (int pt = 0; pt < boundary.cloud.width; pt++) {
    PointXYZExt vtx;

    int pt_step = point_step * pt;
    vtx.x = *reinterpret_cast<const float*>(&extra_elem[pt_step]);
    vtx.y = *reinterpret_cast<const float*>(&extra_elem[pt_step + 4]);
    vtx.z = *reinterpret_cast<const float*>(&extra_elem[pt_step + 8]);

    auto pp = std::find(src_cloud.begin(), src_cloud.end(), vtx);

    if (pp != src_cloud.end()) {
      int index = std::distance(src_cloud.begin(), pp);
      duplicate_index.insert(index);
    }
  }

  std::vector<Vertices> remain_vertices;
  for (int pt = 0; pt < input.polygons.size(); pt++) {
    bool found = false;
    if ((duplicate_index.find(input.polygons[pt].vertices[0]) !=
         duplicate_index.end()) &&
        (duplicate_index.find(input.polygons[pt].vertices[1]) !=
         duplicate_index.end()) &&
        (duplicate_index.find(input.polygons[pt].vertices[2]) != duplicate_index.end()))
      found = true;

    if (!found)
      remain_vertices.push_back({input.polygons[pt].vertices[0],
                                 input.polygons[pt].vertices[1],
                                 input.polygons[pt].vertices[2]});
  }

  input.polygons.clear();
  input.polygons.reserve(remain_vertices.size());

  for (auto vtx : remain_vertices) {
    pcl::Vertices v;
    v.vertices.resize(3);
    v.vertices[0] = vtx.x;
    v.vertices[1] = vtx.y;
    v.vertices[2] = vtx.z;
    input.polygons.emplace_back(v);
  }
}

/////////////////////////////////////////////////////////////////////////////////////////////
template <typename PointInT>
void
pcl::GreedyProjectionTriangulationOMP<PointInT>::meshCleanup(pcl::PolygonMesh& output)
{
  typename pcl::PointCloud<PointInT>::Ptr new_cloud(new pcl::PointCloud<PointInT>());
  std::map<PointNormalExt<PointInT>, int> main_cloud_map;
  std::multimap<PointNormalExt<PointInT>, int> duplicate_cloud_map;
  std::vector<Link> duplicate_indices;

  int unique_count = 0;
  int point_step = output.cloud.point_step;
  auto cloud_elem = output.cloud.data;
  for (int i = 0; i < output.cloud.width; i++) {
    PointNormalExt<PointInT> pt;
    int pt_step = point_step * i;

    std::memcpy(&pt.pt, &cloud_elem[pt_step], point_step);

    auto pp = main_cloud_map.find(pt);
    if (pp == main_cloud_map.end()) {
      main_cloud_map.insert({pt, unique_count});
      new_cloud->push_back(pt.pt);

      if (i != unique_count) {
        Link l(i, unique_count);
        duplicate_indices.push_back(l);
      }
      unique_count++;
    }
    else {
      duplicate_cloud_map.insert({pt, i});
    }
  }

  for (auto elm : duplicate_cloud_map) {
    auto pp = main_cloud_map.find(elm.first);

    if (pp->second != elm.second) {
      Link l(elm.second, pp->second);
      duplicate_indices.push_back(l);
    }
  }

  tbb::parallel_sort(
      duplicate_indices.begin(),
      duplicate_indices.end(),
      [](const Link& pt1, const Link& pt2) { return pt1.left < pt2.left; });

  pcl::toPCLPointCloud2(*new_cloud, output.cloud);

  std::unordered_multimap<int, int> triangle_map_x, triangle_map_y, triangle_map_z;

  for (int i = 0; i < output.polygons.size(); i++) {
    triangle_map_x.insert(std::pair<int, int>(output.polygons[i].vertices[0], i));
    triangle_map_y.insert(std::pair<int, int>(output.polygons[i].vertices[1], i));
    triangle_map_z.insert(std::pair<int, int>(output.polygons[i].vertices[2], i));
  }

  std::vector<std::pair<int, int>> tmp_ins;
  for (auto elm : duplicate_indices) {
    auto its = triangle_map_x.equal_range(elm.left);
    for (auto it = its.first; it != its.second; ++it) {
      tmp_ins.push_back(std::pair<int, int>(elm.right, it->second));
    }
    for (auto i = 0; i < tmp_ins.size(); i++) {
      triangle_map_x.insert(tmp_ins[i]);
    }
    tmp_ins.clear();
    triangle_map_x.erase(elm.left);
    its = triangle_map_y.equal_range(elm.left);
    for (auto it = its.first; it != its.second; ++it) {
      tmp_ins.push_back(std::pair<int, int>(elm.right, it->second));
    }
    for (auto i = 0; i < tmp_ins.size(); i++) {
      triangle_map_y.insert(tmp_ins[i]);
    }
    tmp_ins.clear();
    triangle_map_y.erase(elm.left);
    its = triangle_map_z.equal_range(elm.left);
    for (auto it = its.first; it != its.second; ++it) {
      tmp_ins.push_back(std::pair<int, int>(elm.right, it->second));
    }
    for (auto i = 0; i < tmp_ins.size(); i++) {
      triangle_map_z.insert(tmp_ins[i]);
    }
    tmp_ins.clear();
    triangle_map_z.erase(elm.left);
  }

  // Not tbb::task_group: since oneTBB 2022 it needs a libtbb12 entry point that
  // the distro TBB (2021.x on Jammy/Noble) lacks, and VTK links that TBB.
  tbb::parallel_invoke(
      [&]() {
        for (auto et = triangle_map_x.begin(); et != triangle_map_x.end(); ++et) {
          auto its = triangle_map_x.equal_range(et->first);
          for (auto it = its.first; it != its.second; ++it) {
            output.polygons[it->second].vertices[0] = it->first;
          }
        }
      },
      [&]() {
        for (auto et = triangle_map_y.begin(); et != triangle_map_y.end(); ++et) {
          auto its = triangle_map_y.equal_range(et->first);
          for (auto it = its.first; it != its.second; ++it) {
            output.polygons[it->second].vertices[1] = it->first;
          }
        }
      },
      [&]() {
        for (auto et = triangle_map_z.begin(); et != triangle_map_z.end(); ++et) {
          auto its = triangle_map_z.equal_range(et->first);
          for (auto it = its.first; it != its.second; ++it) {
            output.polygons[it->second].vertices[2] = it->first;
          }
        }
      });

  std::vector<Vertices> temp_vertices;
  temp_vertices.reserve(output.polygons.size());

  tbb::parallel_for(tbb::blocked_range<size_t>(0, output.polygons.size()),
                    [&](const tbb::blocked_range<size_t>& range) {
                      for (size_t pt = range.begin(); pt < range.end(); ++pt) {
                        std::sort(output.polygons[pt].vertices.begin(),
                                  output.polygons[pt].vertices.end());
                      }
                    });

  for (int pt = 0; pt < output.polygons.size(); pt++) {
    Vertices t = {output.polygons[pt].vertices[0],
                  output.polygons[pt].vertices[1],
                  output.polygons[pt].vertices[2]};
    temp_vertices.emplace_back(t);
  }

  tbb::parallel_sort(temp_vertices.begin(), temp_vertices.end());
  temp_vertices.erase(std::unique(temp_vertices.begin(), temp_vertices.end()),
                      temp_vertices.end());

  output.polygons.clear();
  output.polygons.reserve(temp_vertices.size());

  for (auto elm : temp_vertices) {
    pcl::Vertices vtx;
    vtx.vertices.resize(3);
    vtx.vertices[0] = elm.x;
    vtx.vertices[1] = elm.y;
    vtx.vertices[2] = elm.z;
    output.polygons.emplace_back(vtx);
  }
}

#define PCL_INSTANTIATE_GreedyProjectionTriangulationOMP(T)                            \
  template class PCL_EXPORTS pcl::GreedyProjectionTriangulationOMP<T>;

#endif // PCL_SURFACE_OMP_IMPL_GP3_H_
