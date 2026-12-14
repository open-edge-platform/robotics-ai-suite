#include "benchmark_common.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

namespace
{
using namespace flann_benchmark;
using Clock = std::chrono::steady_clock;

void cpu_index_reuse(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto neighbor_count = static_cast<std::size_t>(state.range(2));
    const auto reuse_count = static_cast<std::size_t>(state.range(3));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    const auto query_frames = make_stream_frames(query_count);
    auto dataset = as_matrix(dataset_storage);
    std::vector<float> query_slot(query_count * dimensions);
    SearchOutput output(query_count, neighbor_count);
    const flann::SearchParams params(-1);
    double ingest_seconds = 0.0;
    double build_seconds = 0.0;
    double search_seconds = 0.0;
    double teardown_seconds = 0.0;

    for (auto _ : state)
    {
        const auto build_start = Clock::now();
        auto index = make_cpu_index(dataset);
        const auto build_end = Clock::now();
        build_seconds += std::chrono::duration<double>(build_end - build_start).count();

        for (std::size_t batch = 0; batch < reuse_count; ++batch)
        {
            const auto ingest_start = Clock::now();
            const auto &source = query_frames[batch % query_frames.size()];
            std::copy(source.begin(), source.end(), query_slot.begin());
            const auto ingest_end = Clock::now();
            auto queries = as_matrix(query_slot);
            index->knnSearch(queries, output.index_matrix, output.distance_matrix, neighbor_count,
                             params);
            const auto search_end = Clock::now();
            ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
            search_seconds += std::chrono::duration<double>(search_end - ingest_end).count();
        }

        const auto teardown_start = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();
        teardown_seconds += std::chrono::duration<double>(teardown_end - teardown_start).count();
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_reuse_counters(state, dataset_size, query_count, neighbor_count, reuse_count,
                       ingest_seconds, build_seconds, search_seconds, teardown_seconds);
}

void oneapi_index_reuse(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    const auto query_count = static_cast<std::size_t>(state.range(1));
    const auto neighbor_count = static_cast<std::size_t>(state.range(2));
    const auto reuse_count = static_cast<std::size_t>(state.range(3));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    const auto query_frames = make_stream_frames(query_count);
    sycl::queue queue{sycl::gpu_selector_v};
    SharedUsmBuffer<float> dataset_slot(dataset_storage.size(), queue);
    SharedUsmBuffer<float> query_slot(query_count * dimensions, queue);
    SharedUsmBuffer<int> indices(query_count * neighbor_count, queue);
    SharedUsmBuffer<float> distances(query_count * neighbor_count, queue);
    std::copy(dataset_storage.begin(), dataset_storage.end(), dataset_slot.data());
    std::copy(query_frames.front().begin(), query_frames.front().end(), query_slot.data());
    flann::Matrix<float> dataset(dataset_slot.data(), dataset_size, dimensions);
    flann::Matrix<float> queries(query_slot.data(), query_count, dimensions);
    flann::Matrix<int> index_output(indices.data(), query_count, neighbor_count);
    flann::Matrix<float> distance_output(distances.data(), query_count, neighbor_count);
    flann::SearchParams params(-1);
    params.matrices_in_gpu_ram = true;

    auto host_queries_storage = query_frames.front();
    auto host_dataset = as_matrix(dataset_storage);
    auto host_queries = as_matrix(host_queries_storage);
    auto cpu_index = make_cpu_index(host_dataset);
    auto validation_index = make_oneapi_index(dataset, queue);
    SearchOutput expected(query_count, neighbor_count);
    SearchOutput actual(query_count, neighbor_count);
    const flann::SearchParams cpu_params(-1);
    cpu_index->knnSearch(host_queries, expected.index_matrix, expected.distance_matrix,
                         neighbor_count, cpu_params);
    validation_index->knnSearch(queries, index_output, distance_output, neighbor_count, params);
    std::copy(indices.data(), indices.data() + actual.indices.size(), actual.indices.begin());
    std::copy(distances.data(), distances.data() + actual.distances.size(),
              actual.distances.begin());
    verify_results(expected, actual);
    validation_index.reset();
    cpu_index.reset();

    double ingest_seconds = 0.0;
    double build_seconds = 0.0;
    double search_seconds = 0.0;
    double teardown_seconds = 0.0;
    for (auto _ : state)
    {
        const auto build_start = Clock::now();
        auto index = make_oneapi_index(dataset, queue);
        const auto build_end = Clock::now();
        build_seconds += std::chrono::duration<double>(build_end - build_start).count();

        for (std::size_t batch = 0; batch < reuse_count; ++batch)
        {
            const auto ingest_start = Clock::now();
            const auto &source = query_frames[batch % query_frames.size()];
            std::copy(source.begin(), source.end(), query_slot.data());
            const auto ingest_end = Clock::now();
            index->knnSearch(queries, index_output, distance_output, neighbor_count, params);
            const auto search_end = Clock::now();
            ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
            search_seconds += std::chrono::duration<double>(search_end - ingest_end).count();
        }

        const auto teardown_start = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();
        teardown_seconds += std::chrono::duration<double>(teardown_end - teardown_start).count();
        benchmark::DoNotOptimize(indices.data());
    }
    set_reuse_counters(state, dataset_size, query_count, neighbor_count, reuse_count,
                       ingest_seconds, build_seconds, search_seconds, teardown_seconds);
}

void index_reuse_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t reuse_count : {1, 2, 4, 8, 16})
        benchmark->Args({100000, 16384, 8, reuse_count});
}
} // namespace

BENCHMARK(cpu_index_reuse)
    ->Apply(index_reuse_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_index_reuse)
    ->Apply(index_reuse_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);