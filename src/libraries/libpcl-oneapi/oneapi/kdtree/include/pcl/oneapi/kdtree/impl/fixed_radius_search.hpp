// ----------------------------------------------------------------------------
// -                        Open3D: www.open3d.org                            -
// ----------------------------------------------------------------------------
// The MIT License (MIT)
//
// Copyright (c) 2018-2021 www.open3d.org
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.
// ----------------------------------------------------------------------------
#pragma once

#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif

#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/kdtree/memory_allocation.h>
#include <pcl/oneapi/utils/common.h>

#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>

namespace pcl {
namespace oneapi {
namespace impl {

/// Supported metrics
enum Metric { L1, L2, Linf };

/// Spatial hashing function for integer coordinates.
__device_inline__ size_t
SpatialHash(int x, int y, int z)
{
  return x * 73856096 ^ y * 193649663 ^ z * 83492791;
}

__device_inline__ size_t
SpatialHash(const sycl::int3& xyz)
{
  return SpatialHash(xyz[0], xyz[1], xyz[2]);
}

/// Computes the distance of two points and tests if the distance is below a
/// threshold.
///
/// \tparam METRIC    The distance metric. One of L1, L2, Linf.
/// \tparam T    Floating point type for the distances.
///
/// \param p1           A 3D point
/// \param p2           Another 3D point
/// \param dist         Output parameter for the distance.
/// \param threshold    The scalar threshold.
///
/// \return Returns true if the distance is <= threshold.
///
template <int METRIC = L2, class T>
__device_inline__ bool
NeighborTest(const sycl::float3& p1, const sycl::float3& p2, T& dist, T threshold)
{

  bool result = false;
  if (METRIC == Linf) {
    sycl::float3 d = sycl::fabs(p1 - p2);
    dist = d[0] > d[1] ? d[0] : d[1];
    dist = dist > d[2] ? dist : d[2];
  }
  else if (METRIC == L1) {
    sycl::float3 d = sycl::fabs(p1 - p2);
    dist = (d[0] + d[1] + d[2]);
  }
  else {
    sycl::float3 d = p1 - p2;
    dist = sycl::dot(d, d);
  }
  result = dist <= threshold;
  return result;
}

/// Computes an integer voxel index for a 3D position.
///
/// \param pos               A 3D position.
/// \param inv_voxel_size    The reciprocal of the voxel size
///
__device_inline__ sycl::int3
ComputeVoxelIndex(const sycl::float3& pos, const float& inv_voxel_size)
{

  sycl::float3 ref_coord = pos * inv_voxel_size;

  sycl::int3 voxel_index;
  voxel_index = sycl::floor(ref_coord).template convert<int>();
  return voxel_index;
}

/// Kernel for CountHashTableEntries
template <class T, typename PointT>
void
CountHashTableEntriesKernel(uint32_t* count_table,
                            size_t hash_table_size,
                            T inv_voxel_size,
                            const PointT* points,
                            size_t num_points,
                            sycl::nd_item<2> item_ct1)
{

  const int idx = item_ct1.get_global_linear_id();
  if (idx >= num_points)
    return;

  sycl::float3 pos = sycl::float3(points[idx].x, points[idx].y, points[idx].z);

  sycl::int3 voxel_index = ComputeVoxelIndex(pos, inv_voxel_size);
  size_t hash = SpatialHash(voxel_index) % hash_table_size;

  sycl::atomic_ref<uint32_t,
                   sycl::memory_order::relaxed,
                   sycl::memory_scope::device,
                   sycl::access::address_space::global_space>(count_table[hash + 1])
      .fetch_add(1);
}

/// Counts for each hash entry the number of points that map to this entry.
///
/// \param count_table    Pointer to the table for counting.
///        The first element will not be used, i.e. the
///        number of points for the first hash entry is in count_table[1].
///        This array must be initialized before calling this function.
///
/// \param count_table_size    This is the size of the hash table + 1.
///
/// \param inv_voxel_size    Reciproval of the voxel size
///
/// \param points    Array with the 3D point positions.
///
/// \param num_points    The number of points.
///
template <class T, typename PointT>
void
CountHashTableEntries(sycl::queue& q,
                      uint32_t* count_table,
                      size_t count_table_size,
                      T inv_voxel_size,
                      const PointT* points,
                      size_t num_points)
{

  const int BLOCKSIZE = 64;
  sycl::range<2> block(BLOCKSIZE, 1);
  sycl::range<2> grid(0, 1);
  grid[0] = divUp(num_points, block[0]);

  if (grid[0])
    q.parallel_for(sycl::nd_range<2>(grid * block, block),
                   [=](sycl::nd_item<2> item_ct1) {
                     CountHashTableEntriesKernel<T>(count_table,
                                                    count_table_size - 1,
                                                    inv_voxel_size,
                                                    points,
                                                    num_points,
                                                    item_ct1);
                   })
        .wait();
}

/// Kernel for ComputePointIndexTable
template <class T, typename PointT>
void
ComputePointIndexTableKernel(uint32_t* point_index_table,
                             uint32_t* count_tmp,
                             const uint32_t* const hash_table_cell_splits,
                             size_t hash_table_size,
                             T inv_voxel_size,
                             const PointT* points,
                             const size_t total_points,
                             sycl::nd_item<2> item_ct1)
{

  const int idx = item_ct1.get_global_linear_id();

  if (idx >= total_points)
    return;

  sycl::float3 pos = sycl::float3(points[idx].x, points[idx].y, points[idx].z);

  sycl::int3 voxel_index = ComputeVoxelIndex(pos, inv_voxel_size);
  size_t hash = SpatialHash(voxel_index) % hash_table_size;

  uint32_t pidx =
      sycl::atomic_ref<uint32_t,
                       sycl::memory_order::relaxed,
                       sycl::memory_scope::device,
                       sycl::access::address_space::global_space>(count_tmp[hash])
          .fetch_add(1);

  point_index_table[hash_table_cell_splits[hash] + pidx] = idx;
}

/// Writes the index of the points to the hash cells.
///
/// \param point_index_table    The output array storing the point indices for
///        all cells. Start and end of each cell is defined by
///        \p hash_table_prefix_sum
///
/// \param count_tmp    Temporary memory of size
///                     \p hash_table_cell_splits_size.
///
/// \param hash_table_cell_splits    The row splits array describing the start
///        and end of each cell.
///
/// \param hash_table_cell_splits_size    The size of the hash table.
///
/// \param inv_voxel_size    Reciproval of the voxel size
///
/// \param points    Array with the 3D point positions.
///
/// \param num_points    The number of points.
///
template <class T, typename PointT>
void
ComputePointIndexTable(sycl::queue& q,
                       uint32_t* point_index_table,
                       uint32_t* count_tmp,
                       const uint32_t* const hash_table_cell_splits,
                       size_t hash_table_cell_splits_size,
                       T inv_voxel_size,
                       const PointT* points,
                       size_t num_points)
{

  q.memset(count_tmp, 0, sizeof(uint32_t) * hash_table_cell_splits_size).wait();

  const int BLOCKSIZE = 64;
  sycl::range<2> block(BLOCKSIZE, 1);
  sycl::range<2> grid(0, 1);
  grid[0] = divUp(num_points, block[0]);

  if (grid[0]) {
    q.submit([&](sycl::handler& h) {
       h.parallel_for(sycl::nd_range<2>(grid * block, block),
                      [=](sycl::nd_item<2> item_ct1) {
                        ComputePointIndexTableKernel<T>(point_index_table,
                                                        count_tmp,
                                                        hash_table_cell_splits,
                                                        hash_table_cell_splits_size - 1,
                                                        inv_voxel_size,
                                                        points,
                                                        num_points,
                                                        item_ct1);
                      });
     }).wait();
  }
}

/// Kernel for CountNeighbors
template <Metric METRIC, bool IGNORE_QUERY_POINT, class T, typename PointT>
void
CountNeighborsKernel(uint32_t* neighbors_count,
                     const uint32_t* point_index_table,
                     const uint32_t* hash_table_cell_splits,
                     size_t hash_table_size,
                     const PointT* query_points,
                     size_t num_queries,
                     const PointT* points,
                     const T inv_voxel_size,
                     const T radius,
                     const T threshold,
                     sycl::nd_item<2> item_ct1)
{

  const int query_idx = item_ct1.get_global_linear_id();
  if (query_idx >= num_queries)
    return;

  int count = 0; // counts the number of neighbors for this query point

  sycl::float3 query_pos = sycl::float3(
      query_points[query_idx].x, query_points[query_idx].y, query_points[query_idx].z);

  sycl::int3 voxel_index = ComputeVoxelIndex(query_pos, inv_voxel_size);
  int hash = SpatialHash(voxel_index) % hash_table_size;

  int bins_to_visit[8] = {hash, -1, -1, -1, -1, -1, -1, -1};

  for (int dz = -1; dz <= 1; dz += 2)
    for (int dy = -1; dy <= 1; dy += 2)
      for (int dx = -1; dx <= 1; dx += 2) {

        sycl::float3 p = query_pos + radius * sycl::float3(T(dx), T(dy), T(dz));
        voxel_index = ComputeVoxelIndex(p, inv_voxel_size);
        hash = SpatialHash(voxel_index) % hash_table_size;

        // insert without duplicates
        for (int i = 0; i < 8; ++i) {
          if (bins_to_visit[i] == hash) {
            break;
          }
          else if (bins_to_visit[i] == -1) {
            bins_to_visit[i] = hash;
            break;
          }
        }
      }

  for (int bin_i = 0; bin_i < 8; ++bin_i) {
    int bin = bins_to_visit[bin_i];
    if (bin == -1)
      break;

    size_t begin_idx = hash_table_cell_splits[bin];
    size_t end_idx = hash_table_cell_splits[bin + 1];

    for (size_t j = begin_idx; j < end_idx; ++j) {
      uint32_t idx = point_index_table[j];
      sycl::float3 p = sycl::float3(points[idx].x, points[idx].y, points[idx].z);

      if (IGNORE_QUERY_POINT) {
        if (sycl::all(sycl::isequal(query_pos, p)))
          continue;
      }

      T dist;
      if (NeighborTest<METRIC>(p, query_pos, dist, threshold))
        ++count;
    }
  }
  neighbors_count[query_idx] = count;
}

/// Count the number of neighbors for each query point
///
/// \param neighbors_count    Output array for counting the number of neighbors.
///        The size of the array is \p num_queries.
///
/// \param point_index_table    The array storing the point indices for all
///        cells. Start and end of each cell is defined by \p
///        hash_table_cell_splits
///
/// \param hash_table_cell_splits    The row splits array describing the start
///        and end of each cell.
///
/// \param hash_table_cell_splits_size    This is the length of the
///        hash_table_cell_splits array.
///
/// \param query_points    Array with the 3D query positions. This may be the
///        same array as \p points.
///
/// \param num_queries    The number of query points.
///
/// \param points    Array with the 3D point positions.
///
/// \param num_points    The number of points.
///
/// \param inv_voxel_size    Reciproval of the voxel size
///
/// \param radius    The search radius.
///
/// \param metric    One of L1, L2, Linf. Defines the distance metric for the
///        search.
///
/// \param ignore_query_point    If true then points with the same position as
///        the query point will be ignored.
///
template <class T, typename PointT>
void
CountNeighbors(sycl::queue& q,
               uint32_t* neighbors_count,
               const uint32_t* point_index_table,
               const uint32_t* hash_table_cell_splits,
               size_t hash_table_cell_splits_size,
               const PointT* query_points,
               size_t num_queries,
               const PointT* points,
               const T inv_voxel_size,
               const T radius,
               const Metric metric,
               const bool ignore_query_point)
{
  const T threshold = (metric == L2 ? radius * radius : radius);

  const int BLOCKSIZE = 64;
  sycl::range<2> block(BLOCKSIZE, 1);
  sycl::range<2> grid(0, 1);
  grid[0] = divUp(num_queries, block[0]);

  if (grid[0]) {
#define CALL_TEMPLATE(METRIC)                                                          \
  if (METRIC == metric) {                                                              \
    if (ignore_query_point)                                                            \
      q.parallel_for(sycl::nd_range<2>(grid * block, block),                           \
                     [=](sycl::nd_item<2> item_ct1) {                                  \
                       CountNeighborsKernel<METRIC, true, T>(                          \
                           neighbors_count,                                            \
                           point_index_table,                                          \
                           hash_table_cell_splits,                                     \
                           hash_table_cell_splits_size - 1,                            \
                           query_points,                                               \
                           num_queries,                                                \
                           points,                                                     \
                           inv_voxel_size,                                             \
                           radius,                                                     \
                           threshold,                                                  \
                           item_ct1);                                                  \
                     })                                                                \
          .wait();                                                                     \
    else                                                                               \
      q.parallel_for(sycl::nd_range<2>(grid * block, block),                           \
                     [=](sycl::nd_item<2> item_ct1) {                                  \
                       CountNeighborsKernel<METRIC, false, T>(                         \
                           neighbors_count,                                            \
                           point_index_table,                                          \
                           hash_table_cell_splits,                                     \
                           hash_table_cell_splits_size - 1,                            \
                           query_points,                                               \
                           num_queries,                                                \
                           points,                                                     \
                           inv_voxel_size,                                             \
                           radius,                                                     \
                           threshold,                                                  \
                           item_ct1);                                                  \
                     })                                                                \
          .wait();                                                                     \
  }

    CALL_TEMPLATE(L1)
    CALL_TEMPLATE(L2)
    CALL_TEMPLATE(Linf)

#undef CALL_TEMPLATE
  }
}

/// Kernel for WriteNeighborsIndicesAndDistances
template <class T,
          int METRIC,
          bool IGNORE_QUERY_POINT,
          bool RETURN_DISTANCES,
          typename PointT>
void
WriteNeighborsIndicesAndDistancesKernel(int32_t* indices,
                                        T* distances,
                                        const int32_t* neighbors_row_splits,
                                        const uint32_t* point_index_table,
                                        const uint32_t* hash_table_cell_splits,
                                        size_t hash_table_size,
                                        const PointT* query_points,
                                        size_t num_queries,
                                        const PointT* points,
                                        const T inv_voxel_size,
                                        const T radius,
                                        const T threshold,
                                        sycl::nd_item<2> item_ct1)
{
  const int query_idx = item_ct1.get_global_linear_id();
  if (query_idx >= num_queries)
    return;

  int count = 0; // counts the number of neighbors for this query point

  size_t indices_offset = neighbors_row_splits[query_idx];

  sycl::float3 query_pos = sycl::float3(
      query_points[query_idx].x, query_points[query_idx].y, query_points[query_idx].z);

  sycl::int3 voxel_index = ComputeVoxelIndex(query_pos, inv_voxel_size);
  int hash = SpatialHash(voxel_index) % hash_table_size;

  int bins_to_visit[8] = {hash, -1, -1, -1, -1, -1, -1, -1};

  for (int dz = -1; dz <= 1; dz += 2) {
    for (int dy = -1; dy <= 1; dy += 2) {
      for (int dx = -1; dx <= 1; dx += 2) {
        sycl::float3 p = query_pos + radius * sycl::float3(T(dx), T(dy), T(dz));
        voxel_index = ComputeVoxelIndex(p, inv_voxel_size);
        hash = SpatialHash(voxel_index) % hash_table_size;

        // insert without duplicates
        for (int i = 0; i < 8; ++i) {
          if (bins_to_visit[i] == hash) {
            break;
          }
          else if (bins_to_visit[i] == -1) {
            bins_to_visit[i] = hash;
            break;
          }
        }
      }
    }
  }

  for (int bin_i = 0; bin_i < 8; ++bin_i) {
    int bin = bins_to_visit[bin_i];
    if (bin == -1)
      break;

    size_t begin_idx = hash_table_cell_splits[bin];
    size_t end_idx = hash_table_cell_splits[bin + 1];

    for (size_t j = begin_idx; j < end_idx; ++j) {
      uint32_t idx = point_index_table[j];

      sycl::float3 p = sycl::float3(points[idx].x, points[idx].y, points[idx].z);
      if (IGNORE_QUERY_POINT) {
        if (sycl::all(sycl::isequal(query_pos, p)))
          continue;
      }

      T dist;
      if (NeighborTest<METRIC>(p, query_pos, dist, threshold)) {
        indices[indices_offset + count] = idx;
        if (RETURN_DISTANCES) {
          distances[indices_offset + count] = dist;
        }
        ++count;
      }
    }
  }
}

/// Write indices and distances of neighbors for each query point
///
/// \param indices    Output array with the neighbors indices.
///
/// \param distances    Output array with the neighbors distances. May be null
///        if return_distances is false.
///
/// \param neighbors_row_splits    This is the prefix sum which describes
///        start and end of the neighbors and distances for each query point.
///
/// \param point_index_table    The array storing the point indices for all
///        cells. Start and end of each cell is defined by \p
///        hash_table_cell_splits
///
/// \param hash_table_cell_splits    The row splits array describing the start
///        and end of each cell.
///
/// \param hash_table_cell_splits_size    This is the length of the
///        hash_table_cell_splits array.
///
/// \param query_points    Array with the 3D query positions. This may be the
///        same array as \p points.
///
/// \param num_queries    The number of query points.
///
/// \param points    Array with the 3D point positions.
///
/// \param num_points    The number of points.
///
/// \param inv_voxel_size    Reciproval of the voxel size
///
/// \param radius    The search radius.
///
/// \param metric    One of L1, L2, Linf. Defines the distance metric for the
///        search.
///
/// \param ignore_query_point    If true then points with the same position as
///        the query point will be ignored.
///
/// \param return_distances    If true then this function will return the
///        distances for each neighbor to its query point in the same format
///        as the indices.
///        Note that for the L2 metric the squared distances will be returned!!
template <class T, typename PointT>
void
WriteNeighborsIndicesAndDistances(sycl::queue& q,
                                  int32_t* indices,
                                  T* distances,
                                  const int32_t* const neighbors_row_splits,
                                  const uint32_t* const point_index_table,
                                  const uint32_t* const hash_table_cell_splits,
                                  size_t hash_table_cell_splits_size,
                                  const PointT* query_points,
                                  size_t num_queries,
                                  const PointT* points,
                                  const T inv_voxel_size,
                                  const T radius,
                                  const Metric metric,
                                  const bool ignore_query_point,
                                  const bool return_distances)
{
  const T threshold = (metric == L2 ? radius * radius : radius);

  const int BLOCKSIZE = 64;
  sycl::range<2> block(BLOCKSIZE, 1);
  sycl::range<2> grid(0, 1);
  grid[0] = divUp(num_queries, block[0]);

  if (grid[0]) {

#define CALL_TEMPLATE(METRIC, IGNORE_QUERY_POINT, RETURN_DISTANCES)                    \
  if (METRIC == metric && IGNORE_QUERY_POINT == ignore_query_point &&                  \
      RETURN_DISTANCES == return_distances) {                                          \
                                                                                       \
    q.parallel_for(sycl::nd_range<2>(grid * block, block),                             \
                   [=](sycl::nd_item<2> item_ct1) {                                    \
                     WriteNeighborsIndicesAndDistancesKernel<T,                        \
                                                             METRIC,                   \
                                                             IGNORE_QUERY_POINT,       \
                                                             RETURN_DISTANCES>(        \
                         indices,                                                      \
                         distances,                                                    \
                         neighbors_row_splits,                                         \
                         point_index_table,                                            \
                         hash_table_cell_splits,                                       \
                         hash_table_cell_splits_size,                                  \
                         query_points,                                                 \
                         num_queries,                                                  \
                         points,                                                       \
                         inv_voxel_size,                                               \
                         radius,                                                       \
                         threshold,                                                    \
                         item_ct1);                                                    \
                   })                                                                  \
        .wait();                                                                       \
  }

#define CALL_TEMPLATE2(METRIC)                                                         \
  CALL_TEMPLATE(METRIC, true, true)                                                    \
  CALL_TEMPLATE(METRIC, true, false)                                                   \
  CALL_TEMPLATE(METRIC, false, true)                                                   \
  CALL_TEMPLATE(METRIC, false, false)

#define CALL_TEMPLATE3                                                                 \
  CALL_TEMPLATE2(L1)                                                                   \
  CALL_TEMPLATE2(L2)                                                                   \
  CALL_TEMPLATE2(Linf)

    CALL_TEMPLATE3

#undef CALL_TEMPLATE
#undef CALL_TEMPLATE2
#undef CALL_TEMPLATE3
  }
}

template <typename PointT>
void
BuildSpatialHashTable(sycl::queue& q,
                      void* temp,
                      size_t& temp_size,
                      int texture_alignment,
                      const size_t num_points,
                      const PointT* points,
                      const double radius,
                      uint32_t* hash_table_cell_splits,
                      const size_t hash_table_cell_splits_size,
                      uint32_t* hash_table_index)
{

  const bool get_temp_size = !temp;

  if (get_temp_size) {
    temp = (char*)1; // worst case pointer alignment
    temp_size = std::numeric_limits<int64_t>::max();
  }

  MemoryAllocation mem_temp(temp, temp_size, texture_alignment);

  std::pair<uint32_t*, size_t> count_tmp =
      mem_temp.Alloc<uint32_t>(hash_table_cell_splits_size);

  const float voxel_size = 2 * radius;
  const float inv_voxel_size = 1 / voxel_size;
  const size_t hash_table_size = hash_table_cell_splits_size - 1;

  if (!get_temp_size) {
    q.memset(count_tmp.first, 0, sizeof(uint32_t) * count_tmp.second).wait();

    CountHashTableEntries(
        q, count_tmp.first, hash_table_size + 1, inv_voxel_size, points, num_points);

    // compute prefix sum of the hash entry counts and store in
    // hash_table_cell_splits
    ::oneapi::dpl::inclusive_scan(::oneapi::dpl::execution::make_device_policy(q),
                                  count_tmp.first,
                                  count_tmp.first + count_tmp.second,
                                  hash_table_cell_splits);

    // now compute the global indices which allows us to lookup the point index
    // for the entries in the hash cell
    ComputePointIndexTable(q,
                           hash_table_index,
                           count_tmp.first,
                           hash_table_cell_splits,
                           hash_table_size + 1,
                           inv_voxel_size,
                           points,
                           num_points);
  }

  mem_temp.Free(count_tmp);

  if (get_temp_size) {
    // return the memory peak as the required temporary memory size.
    temp_size = mem_temp.MaxUsed();
    return;
  }
}

/*
template <class T>
void SortPairs(int32_t num_segments,
               const int32_t* query_neighbors_row_splits,
               int32_t* indices,
               T* distances) {


  for (int i = 0; i < num_segments; i++)
  {
    const int32_t queries_start_idx = query_neighbors_row_splits[i];
    const size_t num_queries_i = query_neighbors_row_splits[i+1] -
query_neighbors_row_splits[i];

    auto zipped_begin = ::oneapi::dpl::make_zip_iterator(indices + queries_start_idx,
        distances + queries_start_idx);

    std::sort(zipped_begin, zipped_begin + num_queries_i,
              [](auto lhs, auto rhs) { return std::get<1>(lhs) < std::get<1>(rhs); });
  }
}
*/

template <class T, typename PointT>
void
FixedRadiusSearch(sycl::queue& q,
                  void* temp,
                  size_t& temp_size,
                  int texture_alignment,
                  int32_t* query_neighbors_row_splits,
                  size_t num_points,
                  const PointT* points,
                  size_t num_queries,
                  const PointT* queries,
                  const T radius,
                  const size_t queries_row_splits_size,
                  const int32_t* const queries_row_splits,
                  size_t hash_table_cell_splits_size,
                  const uint32_t* const hash_table_cell_splits,
                  const uint32_t* const hash_table_index,
                  const Metric metric,
                  const bool ignore_query_point,
                  const bool return_distances,
                  DeviceArray<int32_t>& indices_out,
                  DeviceArray<T>& distance_out)
try {

  const bool get_temp_size = !temp;

  if (get_temp_size) {
    temp = (char*)1; // worst case pointer alignment
    temp_size = std::numeric_limits<int64_t>::max();
  }

  // return empty output arrays if there are no points
  if ((0 == num_points || 0 == num_queries) && !get_temp_size) {
    q.memset(query_neighbors_row_splits, 0, sizeof(int32_t) * (num_queries + 1));
    indices_out.create(0, &q);

    distance_out.create(0, &q);

    return;
  }

  MemoryAllocation mem_temp(temp, temp_size, texture_alignment);

  const int batch_size = queries_row_splits_size - 1;
  const T voxel_size = 2 * radius;
  const T inv_voxel_size = 1 / voxel_size;
  const size_t hash_table_size = hash_table_cell_splits_size - 1;

  std::pair<uint32_t*, size_t> query_neighbors_count =
      mem_temp.Alloc<uint32_t>(num_queries);

  // we need this value to compute the size of the index array
  int32_t last_prefix_sum_entry = 0;
  if (!get_temp_size) {
    for (int i = 0; i < batch_size; ++i) {

      const size_t queries_start_idx = queries_row_splits[i];
      const PointT* queries_i = queries + queries_row_splits[i];
      const size_t num_queries_i = queries_row_splits[i + 1] - queries_row_splits[i];

      CountNeighbors(q,
                     query_neighbors_count.first + queries_start_idx,
                     hash_table_index,
                     hash_table_cell_splits,
                     hash_table_size + 1,
                     queries_i,
                     num_queries_i,
                     points,
                     inv_voxel_size,
                     radius,
                     metric,
                     ignore_query_point);
    }

    q.memset(query_neighbors_row_splits, 0, sizeof(int32_t));

    ::oneapi::dpl::inclusive_scan(::oneapi::dpl::execution::make_device_policy(q),
                                  query_neighbors_count.first,
                                  query_neighbors_count.first + num_queries,
                                  query_neighbors_row_splits + 1);

    q.memcpy(&last_prefix_sum_entry,
             (query_neighbors_row_splits + num_queries),
             sizeof(int32_t))
        .wait();
  }

  if (get_temp_size) {
    // return the memory peak as the required temporary memory size.
    temp_size = mem_temp.MaxUsed();
    return;
  }

  if (!get_temp_size) {
    // allocate the output array for the neighbor indices
    const size_t num_indices = last_prefix_sum_entry;

    indices_out.create(num_indices, &q);
    distance_out.create(num_indices, &q);

    for (int i = 0; i < batch_size; ++i) {
      const size_t queries_start_idx = queries_row_splits[i];
      const PointT* queries_i = queries + queries_row_splits[i];
      const size_t num_queries_i = queries_row_splits[i + 1] - queries_row_splits[i];

      WriteNeighborsIndicesAndDistances(q,
                                        indices_out.ptr(),
                                        distance_out.ptr(),
                                        query_neighbors_row_splits + queries_start_idx,
                                        hash_table_index,
                                        hash_table_cell_splits,
                                        hash_table_size,
                                        queries_i,
                                        num_queries_i,
                                        points,
                                        inv_voxel_size,
                                        radius,
                                        metric,
                                        ignore_query_point,
                                        return_distances);
    }
  }
} catch (sycl::exception const& exc) {
  std::cerr << exc.what() << "Exception caught at file:" << __FILE__
            << ", line:" << __LINE__ << std::endl;
  std::exit(1);
}

} // namespace impl
} // namespace oneapi
} // namespace pcl
