#include "flanntest_dp_common.h"

namespace
{
using namespace flanntest_dp;

template <typename Metric>
void expect_knn_distances_match_cpu(const flann::Matrix<float> &dataset,
                                    const flann::Matrix<float> &queries, const sycl::queue &queue)
{
    flann::KDTreeSingleIndex<Metric> cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    flann::KDTreeOneAPI3dIndex<Metric> oneapi_index(dataset, queue,
                                                    flann::KDTreeOneAPI3dIndexParams(16));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<typename Metric::ResultType>> expected_distances;
    std::vector<std::vector<int>> actual_indices;
    std::vector<std::vector<typename Metric::ResultType>> actual_distances;
    const flann::SearchParams params(-1);

    cpu_index.knnSearch(queries, expected_indices, expected_distances, 8, params);
    oneapi_index.knnSearch(queries, actual_indices, actual_distances, 8, params);
    expect_distance_rows_equal(expected_distances, actual_distances);
}

TEST(OneAPIIndexLifecycle, DefaultQueueBuildAndRebuildRemainSearchable)
{
    auto points = make_points(64);
    flann::Matrix<float> dataset(points.data(), 64, dimensions);
    flann::Matrix<float> queries(points.data() + 8 * dimensions, 8, dimensions);
    OneAPIIndex oneapi_index(dataset, flann::KDTreeOneAPI3dIndexParams(16));
    CpuIndex cpu_index(dataset, flann::KDTreeSingleIndexParams(16));
    cpu_index.buildIndex();
    const flann::SearchParams params(-1);

    for (int build = 0; build < 2; ++build)
    {
        oneapi_index.buildIndex();
        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        std::vector<std::vector<int>> actual_indices;
        std::vector<std::vector<float>> actual_distances;
        cpu_index.knnSearch(queries, expected_indices, expected_distances, 8, params);
        oneapi_index.knnSearch(queries, actual_indices, actual_distances, 8, params);
        EXPECT_EQ(flann::FLANN_INDEX_KDTREE_ONEAPI, oneapi_index.getType());
        expect_distance_rows_equal(expected_distances, actual_distances);
    }
}

TEST(OneAPIIndexMetrics, L1KnnMatchesCpu)
{
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 32 * dimensions, 16, dimensions);
    sycl::queue queue;

    expect_knn_distances_match_cpu<flann::L1<float>>(dataset, queries, queue);
}

TEST(OneAPIIndexMetrics, L2SimpleKnnMatchesCpu)
{
    auto points = make_points(96);
    flann::Matrix<float> dataset(points.data(), 96, dimensions);
    flann::Matrix<float> queries(points.data() + 32 * dimensions, 16, dimensions);
    sycl::queue queue;

    expect_knn_distances_match_cpu<flann::L2_Simple<float>>(dataset, queries, queue);
}
} // namespace