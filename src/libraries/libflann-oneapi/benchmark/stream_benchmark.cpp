#include "benchmark_common.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

namespace
{
using namespace flann_benchmark;
using Clock = std::chrono::steady_clock;

void cpu_stream_pipeline(benchmark::State &state)
{
    const auto point_count = static_cast<std::size_t>(state.range(0));
    const auto neighbor_count = static_cast<std::size_t>(state.range(1));
    const auto source_frames = make_stream_frames(point_count);
    std::vector<float> input_slot(point_count * dimensions);
    SearchOutput output(point_count, neighbor_count);
    const flann::SearchParams params(-1);
    double ingest_seconds = 0.0;
    double build_seconds = 0.0;
    double search_seconds = 0.0;
    double teardown_seconds = 0.0;
    std::size_t frame = 0;

    for (auto _ : state)
    {
        const auto ingest_start = Clock::now();
        std::copy(source_frames[frame].begin(), source_frames[frame].end(), input_slot.begin());
        const auto ingest_end = Clock::now();
        auto input = as_matrix(input_slot);
        auto index = make_cpu_index(input);
        const auto build_end = Clock::now();
        index->knnSearch(input, output.index_matrix, output.distance_matrix, neighbor_count,
                         params);
        const auto search_end = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();

        ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
        build_seconds += std::chrono::duration<double>(build_end - ingest_end).count();
        search_seconds += std::chrono::duration<double>(search_end - build_end).count();
        teardown_seconds += std::chrono::duration<double>(teardown_end - search_end).count();
        benchmark::DoNotOptimize(output.indices.data());
        frame = (frame + 1) % source_frames.size();
    }
    set_pipeline_counters(state, point_count, neighbor_count, ingest_seconds, build_seconds,
                          search_seconds, teardown_seconds);
}

void oneapi_stream_pipeline(benchmark::State &state)
{
    const auto point_count = static_cast<std::size_t>(state.range(0));
    const auto neighbor_count = static_cast<std::size_t>(state.range(1));
    const auto source_frames = make_stream_frames(point_count);
    sycl::queue queue{sycl::gpu_selector_v};
    SharedUsmBuffer<float> input_slot(point_count * dimensions, queue);
    SharedUsmBuffer<int> indices(point_count * neighbor_count, queue);
    SharedUsmBuffer<float> distances(point_count * neighbor_count, queue);
    flann::Matrix<float> input(input_slot.data(), point_count, dimensions);
    flann::Matrix<int> index_output(indices.data(), point_count, neighbor_count);
    flann::Matrix<float> distance_output(distances.data(), point_count, neighbor_count);
    flann::SearchParams params(-1);
    params.matrices_in_gpu_ram = true;
    auto validation_frame = source_frames.front();
    auto host_input = as_matrix(validation_frame);
    auto cpu_index = make_cpu_index(host_input);
    SearchOutput expected(point_count, neighbor_count);
    SearchOutput actual(point_count, neighbor_count);
    const flann::SearchParams cpu_params(-1);
    std::copy(validation_frame.begin(), validation_frame.end(), input_slot.data());
    auto validation_index = make_oneapi_index(input, queue);
    cpu_index->knnSearch(host_input, expected.index_matrix, expected.distance_matrix,
                         neighbor_count, cpu_params);
    validation_index->knnSearch(input, index_output, distance_output, neighbor_count, params);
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
    std::size_t frame = 0;

    for (auto _ : state)
    {
        const auto ingest_start = Clock::now();
        std::copy(source_frames[frame].begin(), source_frames[frame].end(), input_slot.data());
        const auto ingest_end = Clock::now();
        auto index = make_oneapi_index(input, queue);
        const auto build_end = Clock::now();
        index->knnSearch(input, index_output, distance_output, neighbor_count, params);
        const auto search_end = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();

        ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
        build_seconds += std::chrono::duration<double>(build_end - ingest_end).count();
        search_seconds += std::chrono::duration<double>(search_end - build_end).count();
        teardown_seconds += std::chrono::duration<double>(teardown_end - search_end).count();
        benchmark::DoNotOptimize(indices.data());
        frame = (frame + 1) % source_frames.size();
    }
    set_pipeline_counters(state, point_count, neighbor_count, ingest_seconds, build_seconds,
                          search_seconds, teardown_seconds);
}

void stream_pipeline_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t point_count : {50000, 100000, 250000})
        for (const std::int64_t neighbor_count : {8, 32})
            benchmark->Args({point_count, neighbor_count});
}
} // namespace

BENCHMARK(cpu_stream_pipeline)
    ->Apply(stream_pipeline_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_stream_pipeline)
    ->Apply(stream_pipeline_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);