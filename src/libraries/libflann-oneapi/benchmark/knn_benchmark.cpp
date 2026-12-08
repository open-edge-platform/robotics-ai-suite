#include "benchmark_common.h"

#include <algorithm>
#include <cstdint>

namespace
{
using namespace flann_benchmark;

void cpu_knn(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto neighbor_count = static_cast<std::size_t>(state.range(2));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto query_storage = make_points(query_count, 0x8d7e6f50U);
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto index = make_cpu_index(dataset);
    SearchOutput output(query_count, neighbor_count);
    const flann::SearchParams params(-1);
    index->knnSearch(queries, output.index_matrix, output.distance_matrix, neighbor_count, params);

    for (auto _ : state)
    {
        index->knnSearch(queries, output.index_matrix, output.distance_matrix, neighbor_count,
                         params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_search_counters(state, dataset_size, query_count, neighbor_count);
}

void oneapi_knn(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto neighbor_count = static_cast<std::size_t>(state.range(2));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto query_storage = make_points(query_count, 0x8d7e6f50U);
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    SearchOutput expected(query_count, neighbor_count);
    SearchOutput output(query_count, neighbor_count);
    const flann::SearchParams params(-1);
    cpu_index->knnSearch(queries, expected.index_matrix, expected.distance_matrix, neighbor_count,
                         params);
    oneapi_index->knnSearch(queries, output.index_matrix, output.distance_matrix, neighbor_count,
                            params);
    verify_results(expected, output);

    for (auto _ : state)
    {
        oneapi_index->knnSearch(queries, output.index_matrix, output.distance_matrix,
                                neighbor_count, params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_search_counters(state, dataset_size, query_count, neighbor_count);
}

void oneapi_knn_shared_usm(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto neighbor_count = static_cast<std::size_t>(state.range(2));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto query_storage = make_points(query_count, 0x8d7e6f50U);
    auto dataset = as_matrix(dataset_storage);
    auto host_queries = as_matrix(query_storage);
    sycl::queue queue{sycl::gpu_selector_v};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset, queue);
    SearchOutput expected(query_count, neighbor_count);
    SearchOutput actual(query_count, neighbor_count);
    SharedUsmBuffer<float> queries(query_storage.size(), queue);
    SharedUsmBuffer<int> indices(query_count * neighbor_count, queue);
    SharedUsmBuffer<float> distances(query_count * neighbor_count, queue);
    std::copy(query_storage.begin(), query_storage.end(), queries.data());
    flann::Matrix<float> query_matrix(queries.data(), query_count, dimensions);
    flann::Matrix<int> index_matrix(indices.data(), query_count, neighbor_count);
    flann::Matrix<float> distance_matrix(distances.data(), query_count, neighbor_count);
    const flann::SearchParams cpu_params(-1);
    flann::SearchParams oneapi_params(-1);
    oneapi_params.matrices_in_gpu_ram = true;
    cpu_index->knnSearch(host_queries, expected.index_matrix, expected.distance_matrix,
                         neighbor_count, cpu_params);
    oneapi_index->knnSearch(query_matrix, index_matrix, distance_matrix, neighbor_count,
                            oneapi_params);
    std::copy(indices.data(), indices.data() + actual.indices.size(), actual.indices.begin());
    std::copy(distances.data(), distances.data() + actual.distances.size(),
              actual.distances.begin());
    verify_results(expected, actual);

    for (auto _ : state)
    {
        oneapi_index->knnSearch(query_matrix, index_matrix, distance_matrix, neighbor_count,
                                oneapi_params);
        benchmark::DoNotOptimize(indices.data());
    }
    set_search_counters(state, dataset_size, query_count, neighbor_count);
}

void search_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t dataset_size : {10000, 100000, 1000000})
        for (const std::int64_t query_count : {16, 256, 4096})
            for (const std::int64_t neighbor_count : {1, 8, 32})
                benchmark->Args({dataset_size, query_count, neighbor_count});
}

void crossover_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t query_count : {16384, 65536})
        for (const std::int64_t neighbor_count : {1, 8, 32})
            benchmark->Args({100000, query_count, neighbor_count});
}

void shared_usm_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t query_count : {256, 4096, 16384, 65536})
        for (const std::int64_t neighbor_count : {1, 8, 32})
            benchmark->Args({100000, query_count, neighbor_count});
}
} // namespace

BENCHMARK(cpu_knn)->Apply(search_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_knn)->Apply(search_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_knn)
    ->Name("cpu_knn_crossover")
    ->Apply(crossover_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_knn)
    ->Name("oneapi_knn_crossover")
    ->Apply(crossover_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_knn_shared_usm)
    ->Apply(shared_usm_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);