#include <flann/algorithms/dist.h>
#include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
#include <flann/algorithms/kdtree_single_index.h>
#include <sycl/sycl.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <new>
#include <type_traits>
#include <vector>

namespace
{
template <typename T>
class SharedUsmBuffer
{
public:
  SharedUsmBuffer(std::size_t size, sycl::queue& queue)
      : data_(sycl::malloc_shared<T>(size, queue)), queue_(queue)
  {
    if (!data_)
      throw std::bad_alloc();
  }

  ~SharedUsmBuffer()
  {
    sycl::free(data_, queue_);
  }

  SharedUsmBuffer(const SharedUsmBuffer&) = delete;
  SharedUsmBuffer& operator=(const SharedUsmBuffer&) = delete;

  T* data() const { return data_; }

private:
  T* data_;
  sycl::queue& queue_;
};

bool resident_radius_matches_cpu(
    flann::KDTreeSingleIndex<flann::L2<float>>& stock_index,
    flann::KDTreeOneAPI3dIndex<flann::L2<float>>& index,
    const std::vector<float>& points, float* queries, std::size_t query_count,
    std::size_t max_neighbors, float radius, int* indices, int* counts,
    float* distance_scratch, float* radii = nullptr)
{
  flann::Matrix<float> query_matrix(queries, query_count, 3);
  flann::Matrix<int> index_matrix(indices, query_count, max_neighbors);
  flann::Matrix<int> count_matrix(counts, query_count, 1);
  flann::Matrix<float> scratch_matrix(
      distance_scratch, query_count, max_neighbors);
  flann::SearchParams params(-1);
  params.max_neighbors = static_cast<int>(max_neighbors);

  std::vector<std::vector<int>> expected_indices;
  std::vector<std::vector<float>> expected_distances;
  if (radii)
  {
    expected_indices.resize(query_count);
    expected_distances.resize(query_count);
    for (std::size_t row = 0; row < query_count; ++row)
    {
      flann::Matrix<float> row_query(queries + row * 3, 1, 3);
      std::vector<std::vector<int>> row_indices;
      std::vector<std::vector<float>> row_distances;
      stock_index.radiusSearch(row_query, row_indices, row_distances,
                               radii[row], params);
      expected_indices[row] = std::move(row_indices[0]);
      expected_distances[row] = std::move(row_distances[0]);
    }
  }
  else
  {
    stock_index.radiusSearch(query_matrix, expected_indices, expected_distances,
                             radius, params);
  }
  params.matrices_in_gpu_ram = true;
  int total = 0;
  if (radii)
  {
    flann::Matrix<float> radius_matrix(radii, query_count, 1);
    total = index.radiusSearchResident(
        query_matrix, index_matrix, count_matrix, scratch_matrix,
        radius_matrix, params);
  }
  else
  {
    total = index.radiusSearchResident(
        query_matrix, index_matrix, count_matrix, scratch_matrix, radius, params);
  }

  int counted_total = 0;
  for (std::size_t row = 0; row < query_count; ++row)
  {
    if (counts[row] < 0 ||
        counts[row] != static_cast<int>(expected_indices[row].size()))
      return false;
    counted_total += counts[row];

    std::vector<float> actual_distances;
    actual_distances.reserve(counts[row]);
    for (int column = 0; column < counts[row]; ++column)
    {
      const int neighbor = indices[row * max_neighbors + column];
      if (neighbor < 0 || static_cast<std::size_t>(neighbor) >= points.size() / 3)
        return false;
      float distance = 0.0f;
      for (std::size_t dimension = 0; dimension < 3; ++dimension)
      {
        const float difference = queries[row * 3 + dimension] -
            points[static_cast<std::size_t>(neighbor) * 3 + dimension];
        distance += difference * difference;
      }
      actual_distances.push_back(distance);
    }
    std::sort(actual_distances.begin(), actual_distances.end());
    std::sort(expected_distances[row].begin(), expected_distances[row].end());
    for (std::size_t column = 0; column < actual_distances.size(); ++column)
    {
      if (std::abs(actual_distances[column] - expected_distances[row][column]) >
          1e-5f)
        return false;
    }
  }
  return total == counted_total;
}
}

int main()
{
  using OneAPIIndex = flann::KDTreeOneAPI3dIndex<flann::L2<float>>;

  std::vector<float> points(300);
  for (std::size_t i = 0; i < points.size(); ++i)
    points[i] = static_cast<float>(i % 31) / 31.0f;

  sycl::queue queue;
  flann::Matrix<float> dataset(points.data(), points.size() / 3, 3);
  flann::KDTreeSingleIndex<flann::L2<float>> stock_index(
      dataset, flann::KDTreeSingleIndexParams());
  stock_index.buildIndex();
  OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams());
  index.buildIndex();

  if (index.getType() != flann::FLANN_INDEX_KDTREE_ONEAPI)
    return 1;

  flann::Matrix<float> queries(points.data(), 2, 3);
  std::vector<int> knn_indices;
  std::vector<float> knn_distances;
  static_assert(std::is_same_v<decltype(index.knnSearch(
      queries, knn_indices, knn_distances, 4, flann::SearchParams())), int>);
  if (index.knnSearch(queries, knn_indices, knn_distances, 4,
                      flann::SearchParams()) != 8 ||
      knn_indices.size() != 8 || knn_distances.size() != 8)
    return 2;

  std::vector<std::vector<int>> stock_indices;
  std::vector<std::vector<float>> stock_distances;
  stock_index.knnSearch(queries, stock_indices, stock_distances, 4,
                        flann::SearchParams());
  for (std::size_t row = 0; row < queries.rows; ++row)
  {
    std::vector<float> oneapi_row(
        knn_distances.begin() + row * 4,
        knn_distances.begin() + (row + 1) * 4);
    std::sort(oneapi_row.begin(), oneapi_row.end());
    std::sort(stock_distances[row].begin(), stock_distances[row].end());
    for (std::size_t column = 0; column < 4; ++column)
    {
      if (std::abs(stock_distances[row][column] - oneapi_row[column]) > 1e-5f)
        return 3;
    }
  }

  int unused_index = 0;
  float unused_distance = 0.0f;
  int unused_split = 0;
  flann::Matrix<int> unused_indices(&unused_index, 0, 1);
  flann::Matrix<float> unused_distances(&unused_distance, 0, 1);
  flann::Matrix<int> unused_splits(&unused_split, 0, 1);
  flann::SearchParams count_params;
  count_params.max_neighbors = 0;
  const int neighbor_count = index.radiusSearch(
      queries, unused_indices, unused_distances, unused_splits, 10.0f,
      count_params);
  if (neighbor_count <= 0)
    return 4;

  std::vector<int> radius_indices(neighbor_count);
  std::vector<float> radius_distances(neighbor_count);
  std::vector<int> row_splits(queries.rows + 1);
  flann::Matrix<int> radius_indices_matrix(radius_indices.data(),
                                            radius_indices.size(), 1);
  flann::Matrix<float> radius_distances_matrix(radius_distances.data(),
                                                radius_distances.size(), 1);
  flann::Matrix<int> row_splits_matrix(row_splits.data(), row_splits.size(), 1);
  flann::SearchParams radius_params;
  radius_params.max_neighbors = -1;
  if (index.radiusSearch(queries, radius_indices_matrix,
                         radius_distances_matrix, row_splits_matrix, 10.0f,
                         radius_params) != neighbor_count ||
      row_splits.front() != 0 || row_splits.back() != neighbor_count ||
      !std::is_sorted(row_splits.begin(), row_splits.end()))
    return 5;

  flann::Matrix<int> short_indices(radius_indices.data(), neighbor_count - 1, 1);
  try
  {
    index.radiusSearch(queries, short_indices, radius_distances_matrix,
                       row_splits_matrix, 10.0f, radius_params);
    return 6;
  }
  catch (const flann::FLANNException&)
  {
  }

    constexpr std::size_t resident_query_capacity = 4;
    constexpr std::size_t resident_max_neighbors = 8;
    SharedUsmBuffer<float> resident_queries(resident_query_capacity * 3, queue);
    SharedUsmBuffer<int> resident_indices(
      resident_query_capacity * resident_max_neighbors, queue);
    SharedUsmBuffer<int> resident_counts(resident_query_capacity, queue);
    SharedUsmBuffer<float> resident_distance_scratch(
      resident_query_capacity * resident_max_neighbors, queue);
    SharedUsmBuffer<float> resident_radii(resident_query_capacity, queue);

    std::copy_n(points.data(), resident_query_capacity * 3,
          resident_queries.data());
    if (!resident_radius_matches_cpu(
        stock_index, index, points, resident_queries.data(),
        resident_query_capacity, resident_max_neighbors, 0.25f,
        resident_indices.data(), resident_counts.data(),
        resident_distance_scratch.data()))
    return 7;

  for (std::size_t row = 0; row < resident_query_capacity; ++row)
    std::copy_n(points.data() + (points.size() / 3 - row - 1) * 3, 3,
                resident_queries.data() + row * 3);
  if (!resident_radius_matches_cpu(
        stock_index, index, points, resident_queries.data(), 2,
        resident_max_neighbors, 1.0f, resident_indices.data(),
        resident_counts.data(), resident_distance_scratch.data()))
    return 8;

  for (std::size_t row = 0; row < resident_query_capacity; ++row)
    resident_radii.data()[row] = row % 2 == 0 ? 0.25f : 1.0f;
  if (!resident_radius_matches_cpu(
          stock_index, index, points, resident_queries.data(),
          resident_query_capacity, resident_max_neighbors, 0.0f,
          resident_indices.data(), resident_counts.data(),
          resident_distance_scratch.data(), resident_radii.data()))
    return 9;

  flann::Matrix<float> resident_query_matrix(
      resident_queries.data(), resident_query_capacity, 3);
  flann::Matrix<int> resident_index_matrix(
      resident_indices.data(), resident_query_capacity, resident_max_neighbors);
  flann::Matrix<int> resident_count_matrix(
      resident_counts.data(), resident_query_capacity, 1);
  flann::Matrix<float> resident_scratch_matrix(
      resident_distance_scratch.data(), resident_query_capacity,
      resident_max_neighbors);
  flann::SearchParams resident_params(-1);
  resident_params.matrices_in_gpu_ram = true;
  resident_params.max_neighbors = 0;
  try
  {
    index.radiusSearchResident(
        resident_query_matrix, resident_index_matrix, resident_count_matrix,
        resident_scratch_matrix, 1.0f, resident_params);
    return 10;
  }
  catch (const flann::FLANNException&)
  {
  }

  resident_params.max_neighbors = resident_max_neighbors;
  flann::Matrix<int> short_resident_indices(
      resident_indices.data(), resident_query_capacity,
      resident_max_neighbors - 1);
  try
  {
    index.radiusSearchResident(
        resident_query_matrix, short_resident_indices, resident_count_matrix,
        resident_scratch_matrix, 1.0f, resident_params);
    return 11;
  }
  catch (const flann::FLANNException&)
  {
  }

  flann::Matrix<int> short_resident_counts(
      resident_counts.data(), resident_query_capacity - 1, 1);
  try
  {
    index.radiusSearchResident(
        resident_query_matrix, resident_index_matrix, short_resident_counts,
        resident_scratch_matrix, 1.0f, resident_params);
    return 12;
  }
  catch (const flann::FLANNException&)
  {
  }

  flann::Matrix<float> short_resident_radii(
      resident_radii.data(), resident_query_capacity - 1, 1);
  try
  {
    index.radiusSearchResident(
        resident_query_matrix, resident_index_matrix, resident_count_matrix,
        resident_scratch_matrix, short_resident_radii, resident_params);
    return 13;
  }
  catch (const flann::FLANNException&)
  {
  }

  std::cout << "oneAPI consumer checks passed on "
            << queue.get_device().get_info<sycl::info::device::name>() << '\n';
  return 0;
}