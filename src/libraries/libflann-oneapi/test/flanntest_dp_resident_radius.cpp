#include "flanntest_dp_common.h"

#include <numeric>

namespace
{
using namespace flanntest_dp;

template <typename Metric>
void expect_resident_distances_match_cpu(const CpuIndexFor<Metric> &cpu_index,
                                         const std::vector<float> &points, float *queries,
                                         std::size_t query_count, std::size_t max_neighbors,
                                         const int *indices, const int *counts, float radius,
                                         const float *radii = nullptr)
{
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    int expected_total = 0;

    for (std::size_t row = 0; row < query_count; ++row)
    {
        flann::Matrix<float> query(queries + row * dimensions, 1, dimensions);
        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        cpu_index.radiusSearch(query, expected_indices, expected_distances,
                               radii ? radii[row] : radius, params);
        ASSERT_EQ(1U, expected_distances.size());
        ASSERT_EQ(expected_distances[0].size(), static_cast<std::size_t>(counts[row]));
        expected_total += counts[row];

        std::vector<float> actual_distances;
        actual_distances.reserve(counts[row]);
        for (int column = 0; column < counts[row]; ++column)
        {
            const int point_index = indices[row * max_neighbors + column];
            ASSERT_GE(point_index, 0);
            ASSERT_LT(static_cast<std::size_t>(point_index), points.size() / dimensions);

            Metric metric;
            actual_distances.push_back(metric(
                queries + row * dimensions,
                points.data() + static_cast<std::size_t>(point_index) * dimensions, dimensions));
        }
        std::sort(actual_distances.begin(), actual_distances.end());
        std::sort(expected_distances[0].begin(), expected_distances[0].end());
        ASSERT_EQ(expected_distances[0].size(), actual_distances.size());
        for (std::size_t column = 0; column < actual_distances.size(); ++column)
            EXPECT_NEAR(expected_distances[0][column], actual_distances[column], 1.0e-4f);
    }

    EXPECT_EQ(expected_total, std::accumulate(counts, counts + query_count, 0));
}

template <typename Metric> class OneAPIResidentScalarRadius : public ::testing::Test
{
};

TYPED_TEST_SUITE(OneAPIResidentScalarRadius, OneAPIMetrics);

TYPED_TEST(OneAPIResidentScalarRadius, MatchesCpuForActiveRows)
{
    constexpr std::size_t query_capacity = 4;
    constexpr std::size_t query_count = 2;
    constexpr std::size_t max_neighbors = 8;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();

    SharedUsmBuffer<float> queries(query_capacity * dimensions, queue);
    SharedUsmBuffer<int> indices(query_capacity * max_neighbors, queue);
    SharedUsmBuffer<int> counts(query_capacity, queue);
    SharedUsmBuffer<float> distance_scratch(query_capacity * max_neighbors, queue);
    std::copy_n(points.data() + 12 * dimensions, query_count * dimensions, queries.data());
    flann::Matrix<float> query_matrix(queries.data(), query_count, dimensions);
    flann::Matrix<int> index_matrix(indices.data(), query_capacity, max_neighbors);
    flann::Matrix<int> count_matrix(counts.data(), query_capacity, 1);
    flann::Matrix<float> scratch_matrix(distance_scratch.data(), query_capacity, max_neighbors);
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    params.matrices_in_gpu_ram = true;

    const int total = oneapi_index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                                                        scratch_matrix, 0.25f, params);
    expect_resident_distances_match_cpu<TypeParam>(cpu_index, points, queries.data(), query_count,
                                                   max_neighbors, indices.data(), counts.data(),
                                                   0.25f);
    EXPECT_EQ(total, std::accumulate(counts.data(), counts.data() + query_count, 0));
}

TEST(OneAPIResidentRadius, PerQueryRadiiMatchCpu)
{
    constexpr std::size_t query_count = 4;
    constexpr std::size_t max_neighbors = 8;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    CpuIndex cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();

    SharedUsmBuffer<float> queries(query_count * dimensions, queue);
    SharedUsmBuffer<int> indices(query_count * max_neighbors, queue);
    SharedUsmBuffer<int> counts(query_count, queue);
    SharedUsmBuffer<float> distance_scratch(query_count * max_neighbors, queue);
    SharedUsmBuffer<float> radii(query_count, queue);
    std::copy_n(points.data() + 24 * dimensions, query_count * dimensions, queries.data());
    const float expected_radii[] = {0.01f, 0.10f, 0.25f, 0.50f};
    std::copy(std::begin(expected_radii), std::end(expected_radii), radii.data());
    flann::Matrix<float> query_matrix(queries.data(), query_count, dimensions);
    flann::Matrix<int> index_matrix(indices.data(), query_count, max_neighbors);
    flann::Matrix<int> count_matrix(counts.data(), query_count, 1);
    flann::Matrix<float> scratch_matrix(distance_scratch.data(), query_count, max_neighbors);
    flann::Matrix<float> radius_matrix(radii.data(), query_count, 1);
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    params.matrices_in_gpu_ram = true;

    const int total = oneapi_index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                                                        scratch_matrix, radius_matrix, params);
    expect_resident_distances_match_cpu(cpu_index, points, queries.data(), query_count,
                                        max_neighbors, indices.data(), counts.data(), 0.0f,
                                        radii.data());
    EXPECT_EQ(total, std::accumulate(counts.data(), counts.data() + query_count, 0));
}

TEST(OneAPIResidentRadius, RejectsInvalidCapacityAndStride)
{
    constexpr std::size_t query_count = 2;
    constexpr std::size_t max_neighbors = 4;
    auto points = make_points(32);
    flann::Matrix<float> dataset(points.data(), 32, dimensions);
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(8));
    oneapi_index.buildIndex();
    SharedUsmBuffer<float> queries(query_count * dimensions, queue);
    SharedUsmBuffer<int> indices(query_count * (max_neighbors + 1), queue);
    SharedUsmBuffer<int> counts(query_count, queue);
    SharedUsmBuffer<float> distance_scratch(query_count * (max_neighbors + 1), queue);
    SharedUsmBuffer<float> radii(query_count, queue);
    std::copy_n(points.data(), query_count * dimensions, queries.data());
    flann::Matrix<float> query_matrix(queries.data(), query_count, dimensions);
    flann::Matrix<int> index_matrix(indices.data(), query_count, max_neighbors);
    flann::Matrix<int> count_matrix(counts.data(), query_count, 1);
    flann::Matrix<float> scratch_matrix(distance_scratch.data(), query_count, max_neighbors);
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    params.matrices_in_gpu_ram = true;

    params.max_neighbors = 0;
    EXPECT_THROW(oneapi_index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                                                   scratch_matrix, 0.25f, params),
                 flann::FLANNException);
    params.max_neighbors = static_cast<int>(max_neighbors);

    flann::Matrix<int> short_indices(indices.data(), query_count, max_neighbors - 1);
    EXPECT_THROW(oneapi_index.radiusSearchResident(query_matrix, short_indices, count_matrix,
                                                   scratch_matrix, 0.25f, params),
                 flann::FLANNException);

    flann::Matrix<int> short_counts(counts.data(), query_count - 1, 1);
    EXPECT_THROW(oneapi_index.radiusSearchResident(query_matrix, index_matrix, short_counts,
                                                   scratch_matrix, 0.25f, params),
                 flann::FLANNException);

    flann::Matrix<float> short_radii(radii.data(), query_count - 1, 1);
    EXPECT_THROW(oneapi_index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                                                   scratch_matrix, short_radii, params),
                 flann::FLANNException);

    flann::Matrix<float> wide_scratch(distance_scratch.data(), query_count, max_neighbors + 1);
    EXPECT_THROW(oneapi_index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                                                   wide_scratch, 0.25f, params),
                 flann::FLANNException);
}

TEST(OneAPIResidentRadius, EmptyQueryBatchIsANoOp)
{
    auto points = make_points(32);
    std::vector<float> no_queries;
    flann::Matrix<float> dataset(points.data(), 32, dimensions);
    flann::Matrix<float> empty_queries(no_queries.data(), 0, dimensions);
    flann::Matrix<int> empty_indices(nullptr, 0, 0);
    flann::Matrix<int> empty_counts(nullptr, 0, 0);
    flann::Matrix<float> empty_scratch(nullptr, 0, 0);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(8));
    index.buildIndex();

    flann::SearchParams params(-1);
    params.max_neighbors = 1;
    EXPECT_EQ(0, index.radiusSearchResident(empty_queries, empty_indices, empty_counts,
                                            empty_scratch, 0.25f, params));
}
} // namespace