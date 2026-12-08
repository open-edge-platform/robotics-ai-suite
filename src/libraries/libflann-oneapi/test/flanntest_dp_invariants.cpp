#include "flanntest_dp_common.h"

#include <cstdio>
#include <limits>
#include <random>

namespace
{
using namespace flanntest_dp;

TEST(OneAPIKnnInvariant, ReportsExactUniqueNeighborIdentitiesAtBoundaries)
{
    std::vector<float> points = {0.0f,  0.0f, 0.0f, 10.0f, 0.0f, 0.0f,
                                 30.0f, 0.0f, 0.0f, 60.0f, 0.0f, 0.0f};
    std::vector<float> query = {9.0f, 0.0f, 0.0f};
    flann::Matrix<float> dataset(points.data(), 4, dimensions);
    flann::Matrix<float> queries(query.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;

    EXPECT_EQ(1, index.knnSearch(queries, indices, distances, 1, flann::SearchParams()));
    ASSERT_EQ(1U, indices.size());
    EXPECT_EQ(std::vector<int>({1}), indices[0]);
    EXPECT_EQ(std::vector<float>({1.0f}), distances[0]);

    EXPECT_EQ(4, index.knnSearch(queries, indices, distances, 4, flann::SearchParams()));
    EXPECT_EQ(std::vector<int>({1, 0, 2, 3}), indices[0]);
    EXPECT_EQ(std::vector<float>({1.0f, 81.0f, 441.0f, 2601.0f}), distances[0]);
}

TEST(OneAPIRadiusInvariant, ExcludesPointsAtTheExactL2RadiusBoundary)
{
    std::vector<float> points = {0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f};
    std::vector<float> query = {0.0f, 0.0f, 0.0f};
    flann::Matrix<float> dataset(points.data(), 3, dimensions);
    flann::Matrix<float> queries(query.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;

    EXPECT_EQ(1, index.radiusSearch(queries, indices, distances, 4.0f, flann::SearchParams(-1)));
    ASSERT_EQ(1U, indices.size());
    EXPECT_EQ(std::vector<int>({0}), indices[0]);
    EXPECT_EQ(std::vector<float>({0.0f}), distances[0]);
}

TEST(OneAPIRadiusInvariant, ReportsEmptyResultsForQueriesOutsideTheRadius)
{
    std::vector<float> points = {0.0f, 0.0f, 0.0f};
    std::vector<float> query = {10.0f, 0.0f, 0.0f};
    flann::Matrix<float> dataset(points.data(), 1, dimensions);
    flann::Matrix<float> queries(query.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;

    EXPECT_EQ(0, index.radiusSearch(queries, indices, distances, 1.0f, flann::SearchParams(-1)));
    ASSERT_EQ(1U, indices.size());
    ASSERT_EQ(1U, distances.size());
    EXPECT_TRUE(indices[0].empty());
    EXPECT_TRUE(distances[0].empty());

    int unused_index = -1;
    float unused_distance = -1.0f;
    std::vector<int> row_splits(2, -1);
    flann::Matrix<int> index_matrix(&unused_index, 0, 1);
    flann::Matrix<float> distance_matrix(&unused_distance, 0, 1);
    flann::Matrix<int> split_matrix(row_splits.data(), row_splits.size(), 1);
    EXPECT_EQ(0, index.radiusSearch(queries, index_matrix, distance_matrix, split_matrix, 1.0f,
                                    flann::SearchParams(-1)));
    EXPECT_EQ(std::vector<int>({0, 0}), row_splits);
}

TEST(OneAPIUnsupportedOperations, RejectUnsupportedMutationAndPersistence)
{
    std::vector<float> points = {1.0f, 2.0f, 3.0f};
    flann::Matrix<float> dataset(points.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    FILE *stream = std::tmpfile();
    ASSERT_NE(nullptr, stream);

    EXPECT_THROW(index.clone(), flann::FLANNException);
    EXPECT_THROW(index.removePoint(0), flann::FLANNException);
    EXPECT_THROW(index.saveIndex(stream), flann::FLANNException);
    EXPECT_THROW(index.loadIndex(stream), flann::FLANNException);
    std::fclose(stream);
}

TEST(OneAPIConstructionBoundary, OnePointAndDuplicateDatasetsRemainSearchable)
{
    std::vector<float> one_point = {1.0f, 2.0f, 3.0f};
    std::vector<float> query = {1.0f, 2.0f, 3.0f};
    flann::Matrix<float> one_point_dataset(one_point.data(), 1, dimensions);
    flann::Matrix<float> queries(query.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex one_point_index(one_point_dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    one_point_index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
    EXPECT_EQ(1, one_point_index.knnSearch(queries, indices, distances, 1, flann::SearchParams()));
    EXPECT_EQ(std::vector<int>({0}), indices[0]);
    EXPECT_EQ(std::vector<float>({0.0f}), distances[0]);

    std::vector<float> duplicates = {1.0f, 2.0f, 3.0f, 1.0f, 2.0f, 3.0f};
    flann::Matrix<float> duplicate_dataset(duplicates.data(), 2, dimensions);
    OneAPIIndex duplicate_index(duplicate_dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    duplicate_index.buildIndex();
    EXPECT_EQ(2, duplicate_index.radiusSearch(queries, indices, distances, 0.1f,
                                              flann::SearchParams(-1)));
    ASSERT_EQ(2U, indices[0].size());
    std::sort(indices[0].begin(), indices[0].end());
    EXPECT_EQ(std::vector<int>({0, 1}), indices[0]);
    EXPECT_EQ(std::vector<float>({0.0f, 0.0f}), distances[0]);
}

TEST(OneAPIConstructionBoundary, RejectsEmptyDatasetsAndInvalidKnnSizes)
{
    std::vector<float> empty_points;
    std::vector<float> point = {1.0f, 2.0f, 3.0f};
    flann::Matrix<float> empty_dataset(empty_points.data(), 0, dimensions);
    flann::Matrix<float> queries(point.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex empty_index(empty_dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    EXPECT_THROW(empty_index.buildIndex(), flann::FLANNException);

    flann::Matrix<float> dataset(point.data(), 1, dimensions);
    OneAPIIndex oversized_leaf_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams());
    EXPECT_THROW(oversized_leaf_index.buildIndex(), flann::FLANNException);

    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
    EXPECT_THROW(index.knnSearch(queries, indices, distances, 0, flann::SearchParams()),
                 flann::FLANNException);
    EXPECT_THROW(index.knnSearch(queries, indices, distances, 2, flann::SearchParams()),
                 flann::FLANNException);
}

TEST(OneAPIConstructionBoundary, EmptyQueryBatchesAreNoOps)
{
    std::vector<float> points = {1.0f, 2.0f, 3.0f};
    std::vector<float> no_points;
    flann::Matrix<float> dataset(points.data(), 1, dimensions);
    flann::Matrix<float> empty_queries(no_points.data(), 0, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();

    std::vector<std::vector<int>> nested_indices = {{0}};
    std::vector<std::vector<float>> nested_distances = {{0.0f}};
    EXPECT_EQ(0, index.knnSearch(empty_queries, nested_indices, nested_distances, 1,
                                 flann::SearchParams()));
    EXPECT_TRUE(nested_indices.empty());
    EXPECT_TRUE(nested_distances.empty());

    nested_indices = {{0}};
    nested_distances = {{0.0f}};
    EXPECT_EQ(0, index.radiusSearch(empty_queries, nested_indices, nested_distances, 1.0f,
                                    flann::SearchParams(-1)));
    EXPECT_TRUE(nested_indices.empty());
    EXPECT_TRUE(nested_distances.empty());

    std::vector<int> packed_indices = {0};
    std::vector<float> packed_distances = {0.0f};
    std::vector<int> row_splits = {0};
    EXPECT_EQ(0, index.radiusSearch(empty_queries, packed_indices, packed_distances, row_splits,
                                    1.0f, flann::SearchParams(-1)));
    EXPECT_TRUE(packed_indices.empty());
    EXPECT_TRUE(packed_distances.empty());
    EXPECT_TRUE(row_splits.empty());

    flann::Matrix<int> empty_indices(nullptr, 0, 0);
    flann::Matrix<float> empty_distances(nullptr, 0, 0);
    flann::Matrix<int> empty_row_splits(nullptr, 0, 0);
    EXPECT_EQ(0, index.radiusSearch(empty_queries, empty_indices, empty_distances, empty_row_splits,
                                    1.0f, flann::SearchParams(-1)));
}

TEST(OneAPINumericInput, RejectsNonFiniteCoordinatesAndInvalidRadii)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    std::vector<float> finite_points = {1.0f, 2.0f, 3.0f};
    std::vector<float> nan_points = {nan, 2.0f, 3.0f};
    std::vector<float> infinity_points = {infinity, 2.0f, 3.0f};
    std::vector<float> nan_query = {nan, 2.0f, 3.0f};
    std::vector<float> infinity_query = {infinity, 2.0f, 3.0f};
    flann::Matrix<float> dataset(finite_points.data(), 1, dimensions);
    flann::Matrix<float> nan_dataset(nan_points.data(), 1, dimensions);
    flann::Matrix<float> infinity_dataset(infinity_points.data(), 1, dimensions);
    flann::Matrix<float> nan_queries(nan_query.data(), 1, dimensions);
    flann::Matrix<float> infinity_queries(infinity_query.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex nan_index(nan_dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    OneAPIIndex infinity_index(infinity_dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    EXPECT_THROW(nan_index.buildIndex(), flann::FLANNException);
    EXPECT_THROW(infinity_index.buildIndex(), flann::FLANNException);

    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
    EXPECT_THROW(index.knnSearch(nan_queries, indices, distances, 1, flann::SearchParams()),
                 flann::FLANNException);
    EXPECT_THROW(index.knnSearch(infinity_queries, indices, distances, 1, flann::SearchParams()),
                 flann::FLANNException);
    EXPECT_THROW(index.radiusSearch(nan_queries, indices, distances, 1.0f, flann::SearchParams(-1)),
                 flann::FLANNException);
    EXPECT_THROW(
        index.radiusSearch(infinity_queries, indices, distances, 1.0f, flann::SearchParams(-1)),
        flann::FLANNException);

    flann::Matrix<float> finite_queries(finite_points.data(), 1, dimensions);
    EXPECT_THROW(
        index.radiusSearch(finite_queries, indices, distances, nan, flann::SearchParams(-1)),
        flann::FLANNException);
    EXPECT_THROW(
        index.radiusSearch(finite_queries, indices, distances, infinity, flann::SearchParams(-1)),
        flann::FLANNException);
    EXPECT_THROW(
        index.radiusSearch(finite_queries, indices, distances, -1.0f, flann::SearchParams(-1)),
        flann::FLANNException);
    std::vector<int> packed_indices(1);
    std::vector<float> packed_distances(1);
    std::vector<int> row_splits(2);
    flann::Matrix<int> packed_index_matrix(packed_indices.data(), 1, 1);
    flann::Matrix<float> packed_distance_matrix(packed_distances.data(), 1, 1);
    flann::Matrix<int> row_split_matrix(row_splits.data(), 1, 2);
    EXPECT_THROW(index.radiusSearch(finite_queries, packed_index_matrix, packed_distance_matrix,
                                    row_split_matrix, -1.0f, flann::SearchParams(-1)),
                 flann::FLANNException);
    EXPECT_EQ(
        0, index.radiusSearch(finite_queries, indices, distances, 0.0f, flann::SearchParams(-1)));
}

TEST(OneAPINumericInput, ValidatesDeviceResidentQueriesWithoutHostDereference)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> points = {1.0f, 2.0f, 3.0f};
    flann::Matrix<float> dataset(points.data(), 1, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    index.buildIndex();

    float *device_queries = sycl::malloc_device<float>(dimensions, queue);
    ASSERT_NE(nullptr, device_queries);
    int *device_result_indices = sycl::malloc_device<int>(1, queue);
    float *device_result_distances = sycl::malloc_device<float>(1, queue);
    ASSERT_NE(nullptr, device_result_indices);
    ASSERT_NE(nullptr, device_result_distances);
    queue.memcpy(device_queries, points.data(), dimensions * sizeof(float)).wait_and_throw();
    flann::Matrix<float> queries(device_queries, 1, dimensions);
    flann::Matrix<int> result_indices(device_result_indices, 1, 1);
    flann::Matrix<float> result_distances(device_result_distances, 1, 1);
    flann::SearchParams params;
    params.matrices_in_gpu_ram = true;

    EXPECT_EQ(1, index.knnSearch(queries, result_indices, result_distances, 1, params));
    int host_result_index = -1;
    float host_result_distance = -1.0f;
    queue.memcpy(&host_result_index, device_result_indices, sizeof(host_result_index))
        .wait_and_throw();
    queue.memcpy(&host_result_distance, device_result_distances, sizeof(host_result_distance))
        .wait_and_throw();
    EXPECT_EQ(0, host_result_index);
    EXPECT_EQ(0.0f, host_result_distance);
    queue.memcpy(device_queries, &nan, sizeof(nan)).wait_and_throw();
    EXPECT_THROW(index.knnSearch(queries, result_indices, result_distances, 1, params),
                 flann::FLANNException);

    queue.memcpy(device_queries, points.data(), dimensions * sizeof(float)).wait_and_throw();
    float *device_radii = sycl::malloc_device<float>(1, queue);
    int *device_resident_indices = sycl::malloc_device<int>(1, queue);
    int *device_resident_counts = sycl::malloc_device<int>(1, queue);
    float *device_resident_scratch = sycl::malloc_device<float>(1, queue);
    ASSERT_NE(nullptr, device_radii);
    ASSERT_NE(nullptr, device_resident_indices);
    ASSERT_NE(nullptr, device_resident_counts);
    ASSERT_NE(nullptr, device_resident_scratch);
    const float radius = 0.25f;
    queue.memcpy(device_radii, &radius, sizeof(radius)).wait_and_throw();
    flann::Matrix<int> resident_indices(device_resident_indices, 1, 1);
    flann::Matrix<int> resident_counts(device_resident_counts, 1, 1);
    flann::Matrix<float> resident_scratch(device_resident_scratch, 1, 1);
    flann::Matrix<float> radii(device_radii, 1, 1);
    params.max_neighbors = 1;
    EXPECT_EQ(1, index.radiusSearchResident(queries, resident_indices, resident_counts,
                                            resident_scratch, radii, params));
    int host_resident_index = -1;
    int host_resident_count = -1;
    float host_resident_distance = -1.0f;
    queue.memcpy(&host_resident_index, device_resident_indices, sizeof(host_resident_index))
        .wait_and_throw();
    queue.memcpy(&host_resident_count, device_resident_counts, sizeof(host_resident_count))
        .wait_and_throw();
    queue.memcpy(&host_resident_distance, device_resident_scratch, sizeof(host_resident_distance))
        .wait_and_throw();
    EXPECT_EQ(0, host_resident_index);
    EXPECT_EQ(1, host_resident_count);
    EXPECT_EQ(0.0f, host_resident_distance);
    queue.memcpy(device_radii, &nan, sizeof(nan)).wait_and_throw();
    EXPECT_THROW(index.radiusSearchResident(queries, resident_indices, resident_counts,
                                            resident_scratch, radii, params),
                 flann::FLANNException);

    sycl::free(device_resident_scratch, queue);
    sycl::free(device_resident_counts, queue);
    sycl::free(device_resident_indices, queue);
    sycl::free(device_radii, queue);
    sycl::free(device_result_distances, queue);
    sycl::free(device_result_indices, queue);
    sycl::free(device_queries, queue);
}

template <typename Metric> class OneAPIDegenerateGeometry : public ::testing::Test
{
};

TYPED_TEST_SUITE(OneAPIDegenerateGeometry, OneAPIMetrics);

TYPED_TEST(OneAPIDegenerateGeometry, CollinearAndPlanarInputsMatchCpu)
{
    std::vector<float> points = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f,
                                 3.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 2.0f, 2.0f, 0.0f,
                                 4.0f, 2.0f, 0.0f, 6.0f, 2.0f, 0.0f, 8.0f, 2.0f, 0.0f};
    std::vector<float> query_points = {0.2f, 0.0f, 0.0f, 2.8f, 0.0f, 0.0f, 3.9f, 2.0f, 0.0f};
    flann::Matrix<float> dataset(points.data(), points.size() / dimensions, dimensions);
    flann::Matrix<float> queries(query_points.data(), query_points.size() / dimensions, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(1));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(1));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    std::vector<std::vector<int>> actual_indices;
    std::vector<std::vector<float>> actual_distances;
    const flann::SearchParams params(-1);

    cpu_index.knnSearch(queries, expected_indices, expected_distances, 3, params);
    oneapi_index.knnSearch(queries, actual_indices, actual_distances, 3, params);
    expect_distance_rows_equal(expected_distances, actual_distances);
}

TYPED_TEST(OneAPIDegenerateGeometry, NonPowerOfTwoTreesMatchCpuForLowLeafLimits)
{
    for (const std::size_t point_count : {5U, 7U, 13U, 31U})
    {
        for (const int leaf_max_size : {2, 3})
        {
            auto points = make_points(point_count);
            flann::Matrix<float> dataset(points.data(), point_count, dimensions);
            flann::Matrix<float> queries(points.data(), std::min<std::size_t>(3, point_count),
                                         dimensions);
            CpuIndexFor<TypeParam> cpu_index(dataset,
                                             flann::KDTreeSingleIndexParams(leaf_max_size));
            sycl::queue queue;
            OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue,
                                                   flann::KDTreeOneAPI3dIndexParams(leaf_max_size));
            cpu_index.buildIndex();
            oneapi_index.buildIndex();

            const std::size_t neighbor_count = std::min<std::size_t>(3, point_count);
            const flann::SearchParams params(-1);
            std::vector<std::vector<int>> expected_indices;
            std::vector<std::vector<float>> expected_distances;
            std::vector<std::vector<int>> actual_indices;
            std::vector<std::vector<float>> actual_distances;
            EXPECT_EQ(static_cast<int>(queries.rows * neighbor_count),
                      cpu_index.knnSearch(queries, expected_indices, expected_distances,
                                          neighbor_count, params));
            EXPECT_EQ(static_cast<int>(queries.rows * neighbor_count),
                      oneapi_index.knnSearch(queries, actual_indices, actual_distances,
                                             neighbor_count, params));
            expect_distance_rows_equal(expected_distances, actual_distances);

            cpu_index.radiusSearch(queries, expected_indices, expected_distances, 0.5f, params);
            oneapi_index.radiusSearch(queries, actual_indices, actual_distances, 0.5f, params);
            expect_distance_rows_equal(expected_distances, actual_distances);
        }
    }
}

TYPED_TEST(OneAPIDegenerateGeometry, FixedSeedRandomInputsMatchCpu)
{
    for (const unsigned int seed : {17U, 29U, 43U, 71U, 113U, 191U, 307U, 509U})
    {
        std::mt19937 generator(seed);
        std::uniform_real_distribution<float> coordinate(-4.0f, 4.0f);
        const std::size_t point_count = 5 + generator() % 27;
        const std::size_t query_count = 1 + generator() % 5;
        const int leaf_max_size = 1 + generator() % 8;
        const std::size_t neighbor_count = 1 + generator() % std::min<std::size_t>(8, point_count);
        std::vector<float> points(point_count * dimensions);
        std::vector<float> query_points(query_count * dimensions);
        for (float &point : points)
            point = coordinate(generator);
        for (float &query : query_points)
            query = coordinate(generator);

        flann::Matrix<float> dataset(points.data(), point_count, dimensions);
        flann::Matrix<float> queries(query_points.data(), query_count, dimensions);
        CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(leaf_max_size));
        sycl::queue queue;
        OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue,
                                               flann::KDTreeOneAPI3dIndexParams(leaf_max_size));
        cpu_index.buildIndex();
        oneapi_index.buildIndex();

        const flann::SearchParams params(-1);
        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        std::vector<std::vector<int>> actual_indices;
        std::vector<std::vector<float>> actual_distances;
        SCOPED_TRACE(::testing::Message() << "seed=" << seed << ", points=" << point_count
                                          << ", leaf_max_size=" << leaf_max_size);
        cpu_index.knnSearch(queries, expected_indices, expected_distances, neighbor_count, params);
        oneapi_index.knnSearch(queries, actual_indices, actual_distances, neighbor_count, params);
        expect_distance_rows_equal(expected_distances, actual_distances);

        const float radius = 0.35f + static_cast<float>(generator() % 6) * 0.4f;
        cpu_index.radiusSearch(queries, expected_indices, expected_distances, radius, params);
        oneapi_index.radiusSearch(queries, actual_indices, actual_distances, radius, params);
        expect_distance_rows_equal(expected_distances, actual_distances);
    }
}
} // namespace