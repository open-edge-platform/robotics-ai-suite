#include "flanntest_dp_common.h"

namespace
{
using namespace flanntest_dp;

std::vector<std::vector<float>> rows_from_strided_matrix(const flann::Matrix<float> &matrix,
                                                         std::size_t row_count,
                                                         std::size_t column_count)
{
    std::vector<std::vector<float>> rows(row_count);
    for (std::size_t row = 0; row < row_count; ++row)
        rows[row] = {matrix[row], matrix[row] + column_count};
    return rows;
}

std::vector<std::vector<float>> rows_from_strided_splits(const flann::Matrix<float> &distances,
                                                         const flann::Matrix<int> &splits,
                                                         std::size_t query_count)
{
    std::vector<std::vector<float>> rows(query_count);
    for (std::size_t row = 0; row < query_count; ++row)
        for (int column = splits[row][0]; column < splits[row + 1][0]; ++column)
            rows[row].push_back(distances[static_cast<std::size_t>(column)][0]);
    return rows;
}

TEST(OneAPIInputLayout, Float4DatasetBypassesRepackingAndMatchesCpu)
{
    constexpr std::size_t point_count = 32;
    constexpr std::size_t query_count = 8;
    const auto points = make_points(point_count);
    std::vector<sycl::float4> padded_points(point_count);
    for (std::size_t point = 0; point < point_count; ++point)
    {
        padded_points[point] =
            sycl::float4(points[point * dimensions], points[point * dimensions + 1],
                         points[point * dimensions + 2], 0.0f);
    }
    flann::Matrix<float> cpu_dataset(const_cast<float *>(points.data()), point_count, dimensions);
    flann::Matrix<float> oneapi_dataset(reinterpret_cast<float *>(padded_points.data()),
                                        point_count, dimensions, sizeof(sycl::float4));
    flann::Matrix<float> queries(const_cast<float *>(points.data()) + 8 * dimensions, query_count,
                                 dimensions);
    CpuIndex cpu_index(cpu_dataset, flann::KDTreeSingleIndexParams(4));
    sycl::queue queue;
    flann::KDTreeOneAPI3dIndexParams oneapi_params(4);
    oneapi_params["input_is_gpu_float4"] = true;
    OneAPIIndex oneapi_index(oneapi_dataset, queue, oneapi_params);
    cpu_index.buildIndex();
    oneapi_index.buildIndex();

    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    std::vector<std::vector<int>> actual_indices;
    std::vector<std::vector<float>> actual_distances;
    cpu_index.knnSearch(queries, expected_indices, expected_distances, 4, flann::SearchParams(-1));
    oneapi_index.knnSearch(queries, actual_indices, actual_distances, 4, flann::SearchParams(-1));
    expect_distance_rows_equal(expected_distances, actual_distances);
}

TEST(OneAPIInputLayout, DeviceResidentFloat4DatasetBuildsAndMatchesCpu)
{
    constexpr std::size_t point_count = 256;
    constexpr std::size_t query_count = 16;
    const auto points = make_points(point_count);
    std::vector<sycl::float4> padded_points(point_count);
    for (std::size_t point = 0; point < point_count; ++point)
    {
        padded_points[point] =
            sycl::float4(points[point * dimensions], points[point * dimensions + 1],
                         points[point * dimensions + 2], 0.0f);
    }

    sycl::queue queue;
    sycl::float4 *device_points = sycl::malloc_device<sycl::float4>(point_count, queue);
    ASSERT_NE(nullptr, device_points);
    try
    {
        queue.memcpy(device_points, padded_points.data(), point_count * sizeof(sycl::float4))
            .wait_and_throw();

        flann::Matrix<float> cpu_dataset(const_cast<float *>(points.data()), point_count,
                                         dimensions);
        flann::Matrix<float> oneapi_dataset(reinterpret_cast<float *>(device_points), point_count,
                                            dimensions, sizeof(sycl::float4));
        flann::Matrix<float> queries(const_cast<float *>(points.data()) + 8 * dimensions,
                                     query_count, dimensions);

        CpuIndex cpu_index(cpu_dataset, flann::KDTreeSingleIndexParams(8));
        flann::KDTreeOneAPI3dIndexParams oneapi_params(8);
        oneapi_params["input_is_gpu_float4"] = true;
        OneAPIIndex oneapi_index(oneapi_dataset, queue, oneapi_params);
        cpu_index.buildIndex();
        oneapi_index.buildIndex();

        std::vector<std::vector<int>> expected_indices;
        std::vector<std::vector<float>> expected_distances;
        std::vector<std::vector<int>> actual_indices;
        std::vector<std::vector<float>> actual_distances;
        cpu_index.knnSearch(queries, expected_indices, expected_distances, 4,
                            flann::SearchParams(-1));
        oneapi_index.knnSearch(queries, actual_indices, actual_distances, 4,
                               flann::SearchParams(-1));
        expect_distance_rows_equal(expected_distances, actual_distances);

        cpu_index.radiusSearch(queries, expected_indices, expected_distances, 0.5f,
                               flann::SearchParams(-1));
        oneapi_index.radiusSearch(queries, actual_indices, actual_distances, 0.5f,
                                  flann::SearchParams(-1));
        expect_distance_rows_equal(expected_distances, actual_distances);
    }
    catch (...)
    {
        sycl::free(device_points, queue);
        throw;
    }
    sycl::free(device_points, queue);
}

TEST(OneAPIInputLayout, DeviceResidentFloat4DatasetRejectsNonFiniteValues)
{
    constexpr std::size_t point_count = 16;
    std::vector<sycl::float4> padded_points(point_count, sycl::float4(1.0f, 2.0f, 3.0f, 0.0f));
    padded_points[7] = sycl::float4(1.0f, std::numeric_limits<float>::quiet_NaN(), 3.0f, 0.0f);

    sycl::queue queue;
    sycl::float4 *device_points = sycl::malloc_device<sycl::float4>(point_count, queue);
    ASSERT_NE(nullptr, device_points);
    try
    {
        queue.memcpy(device_points, padded_points.data(), point_count * sizeof(sycl::float4))
            .wait_and_throw();
        flann::Matrix<float> oneapi_dataset(reinterpret_cast<float *>(device_points), point_count,
                                            dimensions, sizeof(sycl::float4));
        flann::KDTreeOneAPI3dIndexParams oneapi_params(4);
        oneapi_params["input_is_gpu_float4"] = true;
        OneAPIIndex oneapi_index(oneapi_dataset, queue, oneapi_params);
        EXPECT_THROW(oneapi_index.buildIndex(), flann::FLANNException);
    }
    catch (...)
    {
        sycl::free(device_points, queue);
        throw;
    }
    sycl::free(device_points, queue);
}

TEST(OneAPIQueryAndResultLayout, StridedMatricesMatchCpu)
{
    constexpr std::size_t point_count = 32;
    constexpr std::size_t query_count = 6;
    constexpr std::size_t neighbor_count = 3;
    constexpr std::size_t query_stride = 5;
    constexpr std::size_t result_stride = 5;
    constexpr std::size_t packed_stride = 2;
    const auto points = make_points(point_count);
    std::vector<float> strided_queries(query_count * query_stride, -99.0f);
    std::vector<float> compact_queries(query_count * dimensions);
    for (std::size_t row = 0; row < query_count; ++row)
        for (std::size_t column = 0; column < dimensions; ++column)
        {
            const float value = points[(row + 8) * dimensions + column];
            strided_queries[row * query_stride + column] = value;
            compact_queries[row * dimensions + column] = value;
        }
    flann::Matrix<float> dataset(const_cast<float *>(points.data()), point_count, dimensions);
    flann::Matrix<float> cpu_queries(compact_queries.data(), query_count, dimensions);
    flann::Matrix<float> oneapi_queries(strided_queries.data(), query_count, dimensions,
                                        query_stride * sizeof(float));
    CpuIndex cpu_index(dataset, flann::KDTreeSingleIndexParams(4));
    sycl::queue queue;
    OneAPIIndex oneapi_index(dataset, queue, flann::KDTreeOneAPI3dIndexParams(4));
    cpu_index.buildIndex();
    oneapi_index.buildIndex();
    const flann::SearchParams params(-1);

    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    cpu_index.knnSearch(cpu_queries, expected_indices, expected_distances, neighbor_count, params);
    std::vector<int> knn_indices(query_count * result_stride, -1);
    std::vector<float> knn_distances(query_count * result_stride, -1.0f);
    flann::Matrix<int> knn_index_matrix(knn_indices.data(), query_count, neighbor_count,
                                        result_stride * sizeof(int));
    flann::Matrix<float> knn_distance_matrix(knn_distances.data(), query_count, neighbor_count,
                                             result_stride * sizeof(float));
    EXPECT_EQ(static_cast<int>(query_count * neighbor_count),
              oneapi_index.knnSearch(oneapi_queries, knn_index_matrix, knn_distance_matrix,
                                     neighbor_count, params));
    expect_distance_rows_equal(
        expected_distances,
        rows_from_strided_matrix(knn_distance_matrix, query_count, neighbor_count));

    constexpr float radius = 0.5f;
    cpu_index.radiusSearch(cpu_queries, expected_indices, expected_distances, radius, params);
    std::size_t result_count = 0;
    for (const auto &row : expected_distances)
        result_count += row.size();
    std::vector<int> radius_indices(std::max(result_count, std::size_t(1)) * packed_stride, -1);
    std::vector<float> radius_distances(std::max(result_count, std::size_t(1)) * packed_stride,
                                        -1.0f);
    std::vector<int> radius_splits((query_count + 1) * packed_stride, -1);
    flann::Matrix<int> radius_index_matrix(radius_indices.data(), result_count, 1,
                                           packed_stride * sizeof(int));
    flann::Matrix<float> radius_distance_matrix(radius_distances.data(), result_count, 1,
                                                packed_stride * sizeof(float));
    flann::Matrix<int> radius_split_matrix(radius_splits.data(), query_count + 1, 1,
                                           packed_stride * sizeof(int));
    EXPECT_EQ(static_cast<int>(result_count),
              oneapi_index.radiusSearch(oneapi_queries, radius_index_matrix, radius_distance_matrix,
                                        radius_split_matrix, radius, params));
    expect_distance_rows_equal(
        expected_distances,
        rows_from_strided_splits(radius_distance_matrix, radius_split_matrix, query_count));
}

TEST(OneAPIQueryAndResultLayout, DeviceResidentStridedKnnRemapsAllRowsAndRecoversAfterInvalidQuery)
{
    constexpr std::size_t point_count = 64;
    constexpr std::size_t query_count = 8;
    constexpr std::size_t neighbor_count = 3;
    constexpr std::size_t query_stride = 4;
    constexpr std::size_t result_stride = 5;
    const auto points = make_points(point_count);

    flann::Matrix<float> cpu_dataset(const_cast<float *>(points.data()), point_count, dimensions);
    std::vector<float> compact_queries(query_count * dimensions);
    std::vector<float> strided_queries(query_count * query_stride, 0.0f);
    for (std::size_t row = 0; row < query_count; ++row)
    {
        for (std::size_t col = 0; col < dimensions; ++col)
        {
            const float value = points[(row * 5 + 3) * dimensions + col];
            compact_queries[row * dimensions + col] = value;
            strided_queries[row * query_stride + col] = value;
        }
    }

    flann::Matrix<float> cpu_queries(compact_queries.data(), query_count, dimensions);
    CpuIndex cpu_index(cpu_dataset, flann::KDTreeSingleIndexParams(4));
    cpu_index.buildIndex();

    std::vector<std::vector<int>> expected_indices;
    std::vector<std::vector<float>> expected_distances;
    cpu_index.knnSearch(cpu_queries, expected_indices, expected_distances, neighbor_count,
                        flann::SearchParams(-1));

    sycl::queue queue;
    OneAPIIndex oneapi_index(cpu_dataset, queue, flann::KDTreeOneAPI3dIndexParams(4));
    oneapi_index.buildIndex();

    float *dev_queries = sycl::malloc_device<float>(strided_queries.size(), queue);
    int *dev_indices = sycl::malloc_device<int>(query_count * result_stride, queue);
    float *dev_dists = sycl::malloc_device<float>(query_count * result_stride, queue);
    ASSERT_NE(nullptr, dev_queries);
    ASSERT_NE(nullptr, dev_indices);
    ASSERT_NE(nullptr, dev_dists);

    auto cleanup = [&]()
    {
        sycl::free(dev_queries, queue);
        sycl::free(dev_indices, queue);
        sycl::free(dev_dists, queue);
    };

    try
    {
        flann::Matrix<float> gpu_queries(dev_queries, query_count, dimensions,
                                         query_stride * sizeof(float));
        flann::Matrix<int> gpu_indices(dev_indices, query_count, neighbor_count,
                                       result_stride * sizeof(int));
        flann::Matrix<float> gpu_dists(dev_dists, query_count, neighbor_count,
                                       result_stride * sizeof(float));
        flann::SearchParams gpu_params(-1);
        gpu_params.matrices_in_gpu_ram = true;

        // First trigger a non-finite query on device to verify the fused flag rejects it.
        std::vector<float> bad_queries = strided_queries;
        bad_queries[5 * query_stride + 1] = std::numeric_limits<float>::quiet_NaN();
        queue.memcpy(dev_queries, bad_queries.data(), bad_queries.size() * sizeof(float))
            .wait_and_throw();
        EXPECT_THROW(
            oneapi_index.knnSearch(gpu_queries, gpu_indices, gpu_dists, neighbor_count, gpu_params),
            flann::FLANNException);

        // Next run a valid strided GPU-resident search on the same index to verify both
        // flag reset and full-row vind remapping when result_stride > neighbor_count.
        queue.memcpy(dev_queries, strided_queries.data(), strided_queries.size() * sizeof(float))
            .wait_and_throw();
        oneapi_index.knnSearch(gpu_queries, gpu_indices, gpu_dists, neighbor_count, gpu_params);

        std::vector<int> host_indices(query_count * result_stride, -1);
        std::vector<float> host_dists(query_count * result_stride, -1.0f);
        queue.memcpy(host_indices.data(), dev_indices, host_indices.size() * sizeof(int))
            .wait_and_throw();
        queue.memcpy(host_dists.data(), dev_dists, host_dists.size() * sizeof(float))
            .wait_and_throw();

        for (std::size_t row = 0; row < query_count; ++row)
        {
            for (std::size_t col = 0; col < neighbor_count; ++col)
            {
                const int idx = host_indices[row * result_stride + col];
                const float dist = host_dists[row * result_stride + col];
                ASSERT_GE(idx, 0);
                ASSERT_LT(static_cast<std::size_t>(idx), point_count);
                EXPECT_NEAR(expected_distances[row][col], dist, 1e-4f);
                // Exact self-match on col 0 verifies original dataset index remapping.
                if (col == 0)
                    EXPECT_EQ(static_cast<int>(row * 5 + 3), idx);
            }
        }
    }
    catch (...)
    {
        cleanup();
        throw;
    }
    cleanup();
}
} // namespace