#include "benchmark_common.h"

#include <cstdint>

namespace
{
using namespace flann_benchmark;

void cpu_radius(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto max_neighbors = static_cast<std::size_t>(state.range(2));
    const float radius = radius_for_density(dataset_size, max_neighbors);
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto query_storage = make_points(query_count, 0x8d7e6f50U);
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto index = make_cpu_index(dataset);
    RadiusOutput output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    index->radiusSearch(queries, output.indices, output.distances, radius, params);

    for (auto _ : state)
    {
        index->radiusSearch(queries, output.indices, output.distances, radius, params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_radius_counters(state, dataset_size, query_count, max_neighbors, radius);
}

void oneapi_radius(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto max_neighbors = static_cast<std::size_t>(state.range(2));
    const float radius = radius_for_density(dataset_size, max_neighbors);
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto query_storage = make_points(query_count, 0x8d7e6f50U);
    auto dataset = as_matrix(dataset_storage);
    auto queries = as_matrix(query_storage);
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    RadiusOutput expected;
    RadiusOutput output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(max_neighbors);
    cpu_index->radiusSearch(queries, expected.indices, expected.distances, radius, params);
    oneapi_index->radiusSearch(queries, output.indices, output.distances, radius, params);
    verify_radius_results(expected, output);

    for (auto _ : state)
    {
        oneapi_index->radiusSearch(queries, output.indices, output.distances, radius, params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_radius_counters(state, dataset_size, query_count, max_neighbors, radius);
}

void radius_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t query_count : {256, 4096, 16384})
        for (const std::int64_t max_neighbors : {8, 32})
            benchmark->Args({100000, query_count, max_neighbors});
}
} // namespace

BENCHMARK(cpu_radius)->Apply(radius_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_radius)->Apply(radius_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);