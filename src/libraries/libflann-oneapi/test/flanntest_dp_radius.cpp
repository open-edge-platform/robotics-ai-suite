#include "flanntest_dp_common.h"

namespace
{
using namespace flanntest_dp;

template <typename Metric>
std::vector<std::vector<float>>
cpu_radius_distances(CpuIndexFor<Metric> &index, const flann::Matrix<float> &queries, float radius,
                     const flann::SearchParams &params)
{
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
    index.radiusSearch(queries, indices, distances, radius, params);
    return distances;
}

std::vector<std::vector<float>> distance_rows_from_splits(const std::vector<float> &distances,
                                                          const std::vector<int> &splits)
{
    std::vector<std::vector<float>> rows;
    for (std::size_t row = 0; row + 1 < splits.size(); ++row)
        rows.emplace_back(distances.begin() + splits[row], distances.begin() + splits[row + 1]);
    return rows;
}

template <typename Metric> class OneAPIRadius : public ::testing::Test
{
};

TYPED_TEST_SUITE(OneAPIRadius, OneAPIMetrics);

TYPED_TEST(OneAPIRadius, NestedVectorResultsMatchCpu)
{
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 16 * dimensions, 24, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    const flann::SearchParams params(-1);

    for (const float radius : {0.01f, 1.0f, 100.0f})
    {
        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        std::vector<std::vector<int>> actual_indices;
        std::vector<std::vector<float>> actual_distances;
        cpu_index.radiusSearch(queries, expected_indices, expected_distances, radius, params);
        oneapi_index.radiusSearch(queries, actual_indices, actual_distances, radius, params);
        EXPECT_EQ(expected_indices.size(), actual_indices.size());
        expect_distance_rows_equal(expected_distances, actual_distances);
    }
}

TYPED_TEST(OneAPIRadius, PackedResultsMatchCpuAndDescribeRows)
{
    constexpr std::size_t query_count = 12;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 24 * dimensions, query_count, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    const float radius = 0.5f;
    flann::SearchParams params(-1);
    const auto expected_distances =
        cpu_radius_distances<TypeParam>(cpu_index, queries, radius, params);
    std::size_t expected_total = 0;
    for (const auto &row : expected_distances)
        expected_total += row.size();

    std::vector<int> flat_indices;
    std::vector<float> flat_distances;
    std::vector<int> flat_splits;
    EXPECT_EQ(static_cast<int>(expected_total),
              oneapi_index.radiusSearch(queries, flat_indices, flat_distances, flat_splits, radius,
                                        params));
    ASSERT_EQ(query_count, flat_splits.size());
    EXPECT_EQ(0, flat_splits.front());
    EXPECT_TRUE(std::is_sorted(flat_splits.begin(), flat_splits.end()));
    ASSERT_EQ(expected_total, flat_indices.size());
    auto flat_boundaries = flat_splits;
    flat_boundaries.push_back(static_cast<int>(expected_total));
    expect_distance_rows_equal(expected_distances,
                               distance_rows_from_splits(flat_distances, flat_boundaries));

    std::vector<int> matrix_indices(expected_total);
    std::vector<float> matrix_distances(expected_total);
    std::vector<int> matrix_splits(query_count + 1);
    flann::Matrix<int> index_matrix(matrix_indices.data(), expected_total, 1);
    flann::Matrix<float> distance_matrix(matrix_distances.data(), expected_total, 1);
    flann::Matrix<int> split_matrix(matrix_splits.data(), query_count + 1, 1);
    EXPECT_EQ(static_cast<int>(expected_total),
              oneapi_index.radiusSearch(queries, index_matrix, distance_matrix, split_matrix,
                                        radius, params));
    EXPECT_EQ(0, matrix_splits.front());
    EXPECT_EQ(static_cast<int>(expected_total), matrix_splits.back());
    EXPECT_TRUE(std::is_sorted(matrix_splits.begin(), matrix_splits.end()));
    EXPECT_EQ(flat_splits, std::vector<int>(matrix_splits.begin(), matrix_splits.end() - 1));
    expect_distance_rows_equal(expected_distances,
                               distance_rows_from_splits(matrix_distances, matrix_splits));
}

TEST(OneAPIRadiusMatrixContract, CountOnlyMatchesMaterializedTotal)
{
    constexpr std::size_t query_count = 12;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 24 * dimensions, query_count, dimensions);
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    oneapi_index.buildIndex();
    const float radius = 0.5f;
    flann::SearchParams count_params;
    count_params.max_neighbors = 0;
    int unused_index = 0;
    float unused_distance = 0.0f;
    int unused_split = 0;
    flann::Matrix<int> unused_indices(&unused_index, 0, 1);
    flann::Matrix<float> unused_distances(&unused_distance, 0, 1);
    flann::Matrix<int> unused_splits(&unused_split, 0, 1);

    const int counted_total = oneapi_index.radiusSearch(queries, unused_indices, unused_distances,
                                                        unused_splits, radius, count_params);
    ASSERT_GT(counted_total, 0);

    std::vector<int> indices(counted_total);
    std::vector<float> distances(counted_total);
    std::vector<int> splits(query_count + 1);
    flann::Matrix<int> index_matrix(indices.data(), indices.size(), 1);
    flann::Matrix<float> distance_matrix(distances.data(), distances.size(), 1);
    flann::Matrix<int> split_matrix(splits.data(), splits.size(), 1);
    flann::SearchParams materialized_params(-1);
    EXPECT_EQ(counted_total, oneapi_index.radiusSearch(queries, index_matrix, distance_matrix,
                                                       split_matrix, radius, materialized_params));
    EXPECT_EQ(counted_total, splits.back());
}

TEST(OneAPIRadiusMatrixContract, RejectsEachInsufficientOutputBuffer)
{
    constexpr std::size_t query_count = 12;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 24 * dimensions, query_count, dimensions);
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    oneapi_index.buildIndex();
    const float radius = 0.5f;
    flann::SearchParams count_params;
    count_params.max_neighbors = 0;
    int unused_index = 0;
    float unused_distance = 0.0f;
    int unused_split = 0;
    flann::Matrix<int> unused_indices(&unused_index, 0, 1);
    flann::Matrix<float> unused_distances(&unused_distance, 0, 1);
    flann::Matrix<int> unused_splits(&unused_split, 0, 1);
    const int total = oneapi_index.radiusSearch(queries, unused_indices, unused_distances,
                                                unused_splits, radius, count_params);
    ASSERT_GT(total, 0);

    std::vector<int> indices(total);
    std::vector<float> distances(total);
    std::vector<int> splits(query_count + 1);
    flann::Matrix<int> index_matrix(indices.data(), indices.size(), 1);
    flann::Matrix<float> distance_matrix(distances.data(), distances.size(), 1);
    flann::Matrix<int> split_matrix(splits.data(), splits.size(), 1);
    flann::SearchParams params(-1);

    flann::Matrix<int> short_indices(indices.data(), indices.size() - 1, 1);
    EXPECT_THROW(oneapi_index.radiusSearch(queries, short_indices, distance_matrix, split_matrix,
                                           radius, params),
                 flann::FLANNException);

    flann::Matrix<float> short_distances(distances.data(), distances.size() - 1, 1);
    EXPECT_THROW(oneapi_index.radiusSearch(queries, index_matrix, short_distances, split_matrix,
                                           radius, params),
                 flann::FLANNException);

    flann::Matrix<int> short_splits(splits.data(), splits.size() - 1, 1);
    EXPECT_THROW(oneapi_index.radiusSearch(queries, index_matrix, distance_matrix, short_splits,
                                           radius, params),
                 flann::FLANNException);
}

TEST(OneAPIRadiusMatrixContract, BoundedAndSortedResultsMatchCpu)
{
    constexpr std::size_t query_count = 12;
    constexpr int max_neighbors = 2;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 24 * dimensions, query_count, dimensions);
    CpuIndex cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    const float radius = 100.0f;
    flann::SearchParams params(max_neighbors);
    params.sorted = true;
    const auto expected_distances =
        cpu_radius_distances<Distance>(cpu_index, queries, radius, params);
    flann::SearchParams count_params;
    count_params.max_neighbors = 0;
    int unused_index = 0;
    float unused_distance = 0.0f;
    int unused_split = 0;
    flann::Matrix<int> unused_indices(&unused_index, 0, 1);
    flann::Matrix<float> unused_distances(&unused_distance, 0, 1);
    flann::Matrix<int> unused_splits(&unused_split, 0, 1);
    const std::size_t capacity = static_cast<std::size_t>(oneapi_index.radiusSearch(
        queries, unused_indices, unused_distances, unused_splits, radius, count_params));
    std::vector<int> indices(capacity);
    std::vector<float> distances(capacity);
    std::vector<int> splits(query_count + 1);
    flann::Matrix<int> index_matrix(indices.data(), indices.size(), 1);
    flann::Matrix<float> distance_matrix(distances.data(), distances.size(), 1);
    flann::Matrix<int> split_matrix(splits.data(), splits.size(), 1);

    const int total = oneapi_index.radiusSearch(queries, index_matrix, distance_matrix,
                                                split_matrix, radius, params);
    ASSERT_EQ(total, splits.back());
    for (std::size_t row = 0; row < query_count; ++row)
        EXPECT_TRUE(
            std::is_sorted(distances.begin() + splits[row], distances.begin() + splits[row + 1]));
    expect_distance_rows_equal(expected_distances, distance_rows_from_splits(distances, splits));

    params.sorted = false;
    EXPECT_EQ(total, oneapi_index.radiusSearch(queries, index_matrix, distance_matrix, split_matrix,
                                               radius, params));
    expect_distance_rows_equal(expected_distances, distance_rows_from_splits(distances, splits));
}
} // namespace