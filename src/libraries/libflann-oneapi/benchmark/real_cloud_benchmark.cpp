#include "benchmark_common.h"

#include <flann/io/hdf5.h>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using namespace flann_benchmark;

constexpr std::size_t neighbor_count = 8;

std::vector<float> load_cloud_array(const char *array_name)
{
    flann::Matrix<float> loaded;
    const std::string path = std::string(FLANN_BENCHMARK_DATA_DIR) + "/cloud.h5";
    flann::load_from_file(loaded, path, array_name);
    std::unique_ptr<float[]> storage(loaded.ptr());
    if (loaded.cols != dimensions)
        throw std::runtime_error("cloud.h5 is not a three-dimensional point cloud");
    return {storage.get(), storage.get() + loaded.rows * loaded.cols};
}

void cpu_real_cloud_knn(benchmark::State &state)
{
    auto dataset_storage = load_cloud_array("dataset");
    auto query_storage = load_cloud_array("query");
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto index = make_cpu_index(dataset);
    SearchOutput output(queries.rows, neighbor_count);
    const flann::SearchParams params(-1);

    for (auto _ : state)
    {
        index->knnSearch(queries, output.index_matrix, output.distance_matrix, neighbor_count,
                         params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_search_counters(state, dataset.rows, queries.rows, neighbor_count);
}

void oneapi_real_cloud_knn(benchmark::State &state)
{
    auto dataset_storage = load_cloud_array("dataset");
    auto query_storage = load_cloud_array("query");
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    SearchOutput expected(queries.rows, neighbor_count);
    SearchOutput actual(queries.rows, neighbor_count);
    const flann::SearchParams params(-1);
    cpu_index->knnSearch(queries, expected.index_matrix, expected.distance_matrix, neighbor_count,
                         params);
    oneapi_index->knnSearch(queries, actual.index_matrix, actual.distance_matrix, neighbor_count,
                            params);
    verify_results(expected, actual);

    for (auto _ : state)
    {
        oneapi_index->knnSearch(queries, actual.index_matrix, actual.distance_matrix,
                                neighbor_count, params);
        benchmark::DoNotOptimize(actual.indices.data());
    }
    set_search_counters(state, dataset.rows, queries.rows, neighbor_count);
}
} // namespace

BENCHMARK(cpu_real_cloud_knn)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_real_cloud_knn)->UseRealTime()->Unit(benchmark::kMillisecond);