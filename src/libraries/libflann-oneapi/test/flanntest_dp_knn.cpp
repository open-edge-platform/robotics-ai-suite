#include "flanntest_dp_common.h"

#include <limits>

namespace
{
using namespace flanntest_dp;

template <typename Metric> class OneAPIKnn : public ::testing::Test
{
};

TYPED_TEST_SUITE(OneAPIKnn, OneAPIMetrics);

TYPED_TEST(OneAPIKnn, NestedVectorResultsMatchCpu)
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

    for (const std::size_t neighbor_count : {1U, 8U, 24U})
    {
        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        std::vector<std::vector<int>> actual_indices;
        std::vector<std::vector<float>> actual_distances;
        cpu_index.knnSearch(queries, expected_indices, expected_distances, neighbor_count, params);
        oneapi_index.knnSearch(queries, actual_indices, actual_distances, neighbor_count, params);
        EXPECT_EQ(expected_indices.size(), actual_indices.size());
        expect_distance_rows_equal(expected_distances, actual_distances);
    }
}

TYPED_TEST(OneAPIKnn, FlatVectorResultsMatchCpu)
{
    constexpr std::size_t query_count = 24;
    constexpr std::size_t neighbor_count = 8;
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 16 * dimensions, query_count, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    const flann::SearchParams params(-1);
    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    std::vector<int> actual_indices;
    std::vector<float> actual_distances;

    cpu_index.knnSearch(queries, expected_indices, expected_distances, neighbor_count, params);
    oneapi_index.knnSearch(queries, actual_indices, actual_distances, neighbor_count, params);
    EXPECT_EQ(query_count * neighbor_count, actual_indices.size());
    expect_distance_rows_equal(expected_distances,
                               distance_rows(actual_distances, query_count, neighbor_count));
}

TYPED_TEST(OneAPIKnn, AsyncGpuResidentSearchMatchesCpuAndHonorsDependencies)
{
    constexpr std::size_t point_count = 96;
    constexpr std::size_t query_count = 24;
    auto points = make_points(point_count);
    flann::Matrix<float> dataset(points.data(), point_count, dimensions);
    flann::Matrix<float> cpu_queries(points.data() + 16 * dimensions, query_count, dimensions);
    CpuIndexFor<TypeParam> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    sycl::queue queue;
    OneAPIIndexFor<TypeParam> oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();

    SharedUsmBuffer<float> gpu_queries_buf(query_count * dimensions, queue);
    flann::SearchParams gpu_params(-1);
    gpu_params.matrices_in_gpu_ram = true;

    for (const std::size_t neighbor_count : {1U, 8U})
    {
        SharedUsmBuffer<int> gpu_indices_buf(query_count * neighbor_count, queue);
        SharedUsmBuffer<float> gpu_dists_buf(query_count * neighbor_count, queue);
        flann::Matrix<float> gpu_queries(gpu_queries_buf.data(), query_count, dimensions);
        flann::Matrix<int> gpu_indices(gpu_indices_buf.data(), query_count, neighbor_count);
        flann::Matrix<float> gpu_dists(gpu_dists_buf.data(), query_count, neighbor_count);

        sycl::event copy_ev = queue.memcpy(gpu_queries_buf.data(), cpu_queries.ptr(),
                                           query_count * dimensions * sizeof(float));
        sycl::event search_ev = oneapi_index.knnSearchGpuAsync(
            gpu_queries, gpu_indices, gpu_dists, neighbor_count, gpu_params, {copy_ev});
        search_ev.wait_and_throw();

        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        cpu_index.knnSearch(cpu_queries, expected_indices, expected_distances, neighbor_count,
                            flann::SearchParams(-1));

        std::vector<float> actual_dists(gpu_dists_buf.data(),
                                        gpu_dists_buf.data() + query_count * neighbor_count);
        expect_distance_rows_equal(expected_distances,
                                   distance_rows(actual_dists, query_count, neighbor_count));

        TypeParam metric;
        for (std::size_t row = 0; row < query_count; ++row)
        {
            for (std::size_t col = 0; col < neighbor_count; ++col)
            {
                const int idx = gpu_indices_buf.data()[row * neighbor_count + col];
                ASSERT_GE(idx, 0);
                ASSERT_LT(static_cast<std::size_t>(idx), point_count);
                const float recomputed =
                    metric(cpu_queries[row], points.data() + idx * dimensions, dimensions);
                EXPECT_NEAR(recomputed, gpu_dists_buf.data()[row * neighbor_count + col], 1.0e-4f);
            }
        }
    }
}

TEST(OneAPIKnnAsync, PreconditionsEmptyBatchAndNonFiniteFallback)
{
    auto points = make_points(16);
    flann::Matrix<float> dataset(points.data(), 16, dimensions);
    sycl::queue queue;
    OneAPIIndex index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(4));
    index.buildIndex();

    SharedUsmBuffer<float> queries_buf(2 * dimensions, queue);
    SharedUsmBuffer<int> indices_buf(2 * 2, queue);
    SharedUsmBuffer<float> dists_buf(2 * 2, queue);
    flann::Matrix<float> queries(queries_buf.data(), 2, dimensions);
    flann::Matrix<int> indices(indices_buf.data(), 2, 2);
    flann::Matrix<float> dists(dists_buf.data(), 2, 2);

    flann::SearchParams host_params(-1);
    host_params.matrices_in_gpu_ram = false;
    EXPECT_THROW(index.knnSearchGpuAsync(queries, indices, dists, 1, host_params),
                 flann::FLANNException);

    flann::SearchParams gpu_params(-1);
    gpu_params.matrices_in_gpu_ram = true;
    EXPECT_THROW(index.knnSearchGpuAsync(queries, indices, dists, 0, gpu_params),
                 flann::FLANNException);
    EXPECT_THROW(index.knnSearchGpuAsync(queries, indices, dists, 17, gpu_params),
                 flann::FLANNException);

    flann::Matrix<float> empty_queries(queries_buf.data(), 0, dimensions);
    flann::Matrix<int> empty_indices(indices_buf.data(), 0, 2);
    flann::Matrix<float> empty_dists(dists_buf.data(), 0, 2);
    index.knnSearchGpuAsync(empty_queries, empty_indices, empty_dists, 2, gpu_params)
        .wait_and_throw();
    sycl::event dep_ev = queue.single_task([=]() {});
    index.knnSearchGpuAsync(empty_queries, empty_indices, empty_dists, 2, gpu_params, {dep_ev})
        .wait_and_throw();

    queries_buf.data()[0] = std::numeric_limits<float>::quiet_NaN();
    queries_buf.data()[1] = 0.0f;
    queries_buf.data()[2] = 0.0f;
    queries_buf.data()[3] = points[0];
    queries_buf.data()[4] = points[1];
    queries_buf.data()[5] = points[2];
    index.knnSearchGpuAsync(queries, indices, dists, 2, gpu_params).wait_and_throw();

    EXPECT_EQ(-1, indices_buf.data()[0]);
    EXPECT_EQ(-1, indices_buf.data()[1]);
    EXPECT_TRUE(std::isnan(dists_buf.data()[0]));
    EXPECT_TRUE(std::isnan(dists_buf.data()[1]));
    EXPECT_EQ(0, indices_buf.data()[2]);
    EXPECT_NEAR(0.0f, dists_buf.data()[2], 1.0e-5f);
}
} // namespace