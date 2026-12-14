#include "flann/algorithms/dist.h"
#include "flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h"
#include "flann/algorithms/kdtree_single_index.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

namespace
{
constexpr std::size_t kDimensions = 3;
constexpr std::size_t kControlBytes = 7;
constexpr std::size_t kMaxPoints = 32;
constexpr std::size_t kMaxQueries = 8;

template <typename T> class SharedUsmBuffer
{
  public:
    SharedUsmBuffer(std::size_t size, sycl::queue &queue)
        : data_(sycl::malloc_shared<T>(size, queue)), queue_(queue)
    {
        if (!data_)
            std::abort();
    }

    ~SharedUsmBuffer() { sycl::free(data_, queue_); }

    T *data() const { return data_; }

  private:
    T *data_;
    sycl::queue &queue_;
};

float decodeCoordinate(uint8_t value)
{
    return (static_cast<float>(value) - 127.5f) * (8.0f / 255.0f);
}

bool equalDistanceRows(const std::vector<std::vector<float>> &expected,
                       const std::vector<std::vector<float>> &actual)
{
    if (expected.size() != actual.size())
        return false;
    for (std::size_t row = 0; row < expected.size(); ++row)
    {
        if (expected[row].size() != actual[row].size())
            return false;
        auto expected_row = expected[row];
        auto actual_row = actual[row];
        std::sort(expected_row.begin(), expected_row.end());
        std::sort(actual_row.begin(), actual_row.end());
        for (std::size_t column = 0; column < expected_row.size(); ++column)
        {
            if (std::fabs(expected_row[column] - actual_row[column]) > 1.0e-4f)
                return false;
        }
    }
    return true;
}

std::vector<std::vector<float>> distanceRowsFromSplits(const std::vector<float> &distances,
                                                       const std::vector<int> &splits)
{
    std::vector<std::vector<float>> rows;
    for (std::size_t row = 0; row + 1 < splits.size(); ++row)
        rows.emplace_back(distances.begin() + splits[row], distances.begin() + splits[row + 1]);
    return rows;
}

template <typename Function> void requireFlannException(Function function)
{
    try
    {
        function();
    }
    catch (const flann::FLANNException &)
    {
        return;
    }
    catch (...)
    {
        std::abort();
    }
    std::abort();
}

void runInvalidCase(const uint8_t *data)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    std::vector<float> points = {1.0f, 2.0f, 3.0f};
    std::vector<float> queries = {1.0f, 2.0f, 3.0f};
    sycl::queue queue;

    switch (data[1] % 6)
    {
    case 0:
    {
        std::vector<float> empty_points;
        flann::Matrix<float> dataset(empty_points.data(), 0, kDimensions);
        flann::KDTreeOneAPI3dIndex<flann::L2<float>> index(dataset, queue,
                                                           flann::KDTreeOneAPI3dIndexParams(1));
        requireFlannException([&] { index.buildIndex(); });
        return;
    }
    case 1:
        points[0] = data[2] & 1 ? nan : infinity;
        break;
    default:
        break;
    }

    flann::Matrix<float> dataset(points.data(), 1, kDimensions);
    flann::Matrix<float> query_matrix(queries.data(), 1, kDimensions);
    flann::KDTreeOneAPI3dIndex<flann::L2<float>> index(dataset, queue,
                                                       flann::KDTreeOneAPI3dIndexParams(1));
    if (data[1] % 6 == 1)
    {
        requireFlannException([&] { index.buildIndex(); });
        return;
    }
    index.buildIndex();

    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
    switch (data[1] % 6)
    {
    case 2:
        queries[0] = data[2] & 1 ? nan : infinity;
        requireFlannException(
            [&] { index.knnSearch(query_matrix, indices, distances, 1, flann::SearchParams()); });
        return;
    case 3:
        requireFlannException(
            [&]
            {
                index.knnSearch(query_matrix, indices, distances, data[2] & 1 ? 0 : 2,
                                flann::SearchParams());
            });
        return;
    case 4:
    {
        const float radius = data[2] % 3 == 0 ? nan : data[2] % 3 == 1 ? infinity : -1.0f;
        requireFlannException(
            [&]
            {
                index.radiusSearch(query_matrix, indices, distances, radius,
                                   flann::SearchParams(-1));
            });
        return;
    }
    default:
    {
        SharedUsmBuffer<float> resident_queries(kDimensions, queue);
        SharedUsmBuffer<int> resident_indices(1, queue);
        SharedUsmBuffer<int> resident_counts(1, queue);
        SharedUsmBuffer<float> resident_distances(1, queue);
        std::copy(queries.begin(), queries.end(), resident_queries.data());
        flann::Matrix<float> resident_query_matrix(resident_queries.data(), 1, kDimensions);
        flann::Matrix<int> resident_index_matrix(resident_indices.data(), 1, 1);
        flann::Matrix<int> resident_count_matrix(resident_counts.data(), 1, 1);
        flann::Matrix<float> resident_distance_matrix(resident_distances.data(), 1, 1);
        flann::SearchParams params(-1);
        params.max_neighbors = 0;
        params.matrices_in_gpu_ram = true;
        requireFlannException(
            [&]
            {
                index.radiusSearchResident(resident_query_matrix, resident_index_matrix,
                                           resident_count_matrix, resident_distance_matrix, 1.0f,
                                           params);
            });
        return;
    }
    }
}

template <typename Metric>
void compareSearches(const std::vector<float> &points, const std::vector<float> &queries,
                     std::size_t point_count, std::size_t query_count, int leaf_max_size,
                     std::size_t neighbor_count, float radius)
{
    flann::Matrix<float> dataset(const_cast<float *>(points.data()), point_count, kDimensions);
    flann::Matrix<float> query_matrix(const_cast<float *>(queries.data()), query_count,
                                      kDimensions);
    flann::KDTreeSingleIndex<Metric> cpu_index(dataset,
                                               flann::KDTreeSingleIndexParams(leaf_max_size));
    sycl::queue queue;
    flann::KDTreeOneAPI3dIndex<Metric> oneapi_index(
        dataset, queue, flann::KDTreeOneAPI3dIndexParams(leaf_max_size));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();

    const flann::SearchParams params(-1);
    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    std::vector<std::vector<int>> actual_indices;
    std::vector<std::vector<float>> actual_distances;
    cpu_index.knnSearch(query_matrix, expected_indices, expected_distances, neighbor_count, params);
    oneapi_index.knnSearch(query_matrix, actual_indices, actual_distances, neighbor_count, params);
    if (!equalDistanceRows(expected_distances, actual_distances))
        std::abort();

    cpu_index.radiusSearch(query_matrix, expected_indices, expected_distances, radius, params);
    oneapi_index.radiusSearch(query_matrix, actual_indices, actual_distances, radius, params);
    if (!equalDistanceRows(expected_distances, actual_distances))
        std::abort();

    if (query_count == 0)
        return;

    std::size_t expected_total = 0;
    for (const auto &row : expected_distances)
        expected_total += row.size();
    std::vector<int> matrix_indices(std::max(expected_total, std::size_t(1)));
    std::vector<float> matrix_distances(std::max(expected_total, std::size_t(1)));
    std::vector<int> matrix_splits(query_count + 1);
    flann::Matrix<int> index_matrix(matrix_indices.data(), expected_total, 1);
    flann::Matrix<float> distance_matrix(matrix_distances.data(), expected_total, 1);
    flann::Matrix<int> split_matrix(matrix_splits.data(), query_count + 1, 1);
    if (oneapi_index.radiusSearch(query_matrix, index_matrix, distance_matrix, split_matrix, radius,
                                  params) != static_cast<int>(expected_total) ||
        !equalDistanceRows(expected_distances,
                           distanceRowsFromSplits(matrix_distances, matrix_splits)))
        std::abort();

    SharedUsmBuffer<float> resident_queries(query_count * kDimensions, queue);
    SharedUsmBuffer<int> resident_indices(query_count * neighbor_count, queue);
    SharedUsmBuffer<int> resident_counts(query_count, queue);
    SharedUsmBuffer<float> resident_distances(query_count * neighbor_count, queue);
    std::copy(queries.begin(), queries.end(), resident_queries.data());
    flann::Matrix<float> resident_query_matrix(resident_queries.data(), query_count, kDimensions);
    flann::Matrix<int> resident_index_matrix(resident_indices.data(), query_count, neighbor_count);
    flann::Matrix<int> resident_count_matrix(resident_counts.data(), query_count, 1);
    flann::Matrix<float> resident_distance_matrix(resident_distances.data(), query_count,
                                                  neighbor_count);
    flann::SearchParams resident_params(-1);
    resident_params.max_neighbors = static_cast<int>(neighbor_count);
    resident_params.matrices_in_gpu_ram = true;
    oneapi_index.radiusSearchResident(resident_query_matrix, resident_index_matrix,
                                      resident_count_matrix, resident_distance_matrix, radius,
                                      resident_params);

    std::vector<std::vector<float>> resident_actual(query_count);
    std::vector<std::vector<float>> resident_expected(query_count);
    for (std::size_t row = 0; row < query_count; ++row)
    {
        flann::Matrix<float> single_query(const_cast<float *>(queries.data()) + row * kDimensions,
                                          1, kDimensions);
        std::vector<std::vector<int>> single_indices;
        std::vector<std::vector<float>> single_distances;
        cpu_index.radiusSearch(single_query, single_indices, single_distances, radius,
                               resident_params);
        if (single_distances.size() != 1)
            std::abort();
        resident_expected[row] = std::move(single_distances.front());
        for (int column = 0; column < resident_counts.data()[row]; ++column)
        {
            const int index = resident_indices.data()[row * neighbor_count + column];
            if (index < 0 || static_cast<std::size_t>(index) >= point_count)
                std::abort();
            Metric metric;
            resident_actual[row].push_back(
                metric(queries.data() + row * kDimensions,
                       points.data() + static_cast<std::size_t>(index) * kDimensions, kDimensions));
        }
    }
    if (!equalDistanceRows(resident_expected, resident_actual))
        std::abort();

    SharedUsmBuffer<float> resident_radii(query_count, queue);
    for (std::size_t row = 0; row < query_count; ++row)
        resident_radii.data()[row] =
            radius * static_cast<float>(row + 1) / static_cast<float>(query_count);
    flann::Matrix<float> resident_radius_matrix(resident_radii.data(), query_count, 1);
    oneapi_index.radiusSearchResident(resident_query_matrix, resident_index_matrix,
                                      resident_count_matrix, resident_distance_matrix,
                                      resident_radius_matrix, resident_params);
    for (std::size_t row = 0; row < query_count; ++row)
    {
        flann::Matrix<float> single_query(const_cast<float *>(queries.data()) + row * kDimensions,
                                          1, kDimensions);
        std::vector<std::vector<int>> single_indices;
        std::vector<std::vector<float>> single_distances;
        cpu_index.radiusSearch(single_query, single_indices, single_distances,
                               resident_radii.data()[row], resident_params);
        if (single_distances.size() != 1 ||
            single_distances.front().size() !=
                static_cast<std::size_t>(resident_counts.data()[row]))
            std::abort();
        resident_actual[row].clear();
        for (int column = 0; column < resident_counts.data()[row]; ++column)
        {
            const int index = resident_indices.data()[row * neighbor_count + column];
            if (index < 0 || static_cast<std::size_t>(index) >= point_count)
                std::abort();
            Metric metric;
            resident_actual[row].push_back(
                metric(queries.data() + row * kDimensions,
                       points.data() + static_cast<std::size_t>(index) * kDimensions, kDimensions));
        }
        resident_expected[row] = std::move(single_distances.front());
    }
    if (!equalDistanceRows(resident_expected, resident_actual))
        std::abort();
}

void runCase(const uint8_t *data, std::size_t size)
{
    const std::size_t point_count = 1 + (data[0] & 0x7f) % kMaxPoints;
    const std::size_t query_count = data[1] % (kMaxQueries + 1);
    // KDTreeOneAPI3dIndex requires leaf_max_size in [1, point_count]; clamp so this stays valid.
    const int leaf_max_size = 1 + data[2] % std::min<std::size_t>(8, point_count);
    const std::size_t neighbor_count = 1 + data[3] % point_count;
    const float radius = static_cast<float>(data[5]) * (4.0f / 255.0f);
    const uint8_t geometry = data[6] % 3;
    std::vector<float> points(point_count * kDimensions);
    std::vector<float> queries(query_count * kDimensions);
    const std::size_t payload_size = size - kControlBytes;
    for (std::size_t index = 0; index < points.size(); ++index)
    {
        const uint8_t value = data[kControlBytes + index % payload_size];
        points[index] = geometry == 1 || (geometry == 2 && index % kDimensions != 0)
                            ? 0.0f
                            : decodeCoordinate(value);
    }
    for (std::size_t index = 0; index < queries.size(); ++index)
    {
        const uint8_t value = data[kControlBytes + (index + points.size()) % payload_size];
        queries[index] = geometry == 1 || (geometry == 2 && index % kDimensions != 0)
                             ? 0.0f
                             : decodeCoordinate(value);
    }

    switch (data[4] % 3)
    {
    case 0:
        compareSearches<flann::L2<float>>(points, queries, point_count, query_count, leaf_max_size,
                                          neighbor_count, radius);
        break;
    case 1:
        compareSearches<flann::L2_Simple<float>>(points, queries, point_count, query_count,
                                                 leaf_max_size, neighbor_count, radius);
        break;
    default:
        compareSearches<flann::L1<float>>(points, queries, point_count, query_count, leaf_max_size,
                                          neighbor_count, radius);
        break;
    }
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    // Warm up SYCL kernel JIT compilation before libFuzzer arms its per-unit timeout.
    const std::vector<float> points = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    const std::vector<float> queries = {0.25f, 0.25f, 0.25f};
    compareSearches<flann::L2<float>>(points, queries, 2, 1, 1, 1, 1.0f);
    compareSearches<flann::L2_Simple<float>>(points, queries, 2, 1, 1, 1, 1.0f);
    compareSearches<flann::L1<float>>(points, queries, 2, 1, 1, 1, 1.0f);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
    if (size <= kControlBytes)
        return 0;
    if (data[0] & 0x80)
    {
        runInvalidCase(data);
        return 0;
    }
    runCase(data, size);
    return 0;
}
