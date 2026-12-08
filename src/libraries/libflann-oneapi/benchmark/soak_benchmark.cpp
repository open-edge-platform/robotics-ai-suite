#include "benchmark_common.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef __linux__
#include <unistd.h>
#endif

namespace
{
using namespace flann_benchmark;
using Clock = std::chrono::steady_clock;

constexpr std::size_t soak_point_count = 100000;
constexpr std::size_t soak_neighbor_count = 8;
constexpr std::size_t default_soak_frames = 1000;

std::size_t soak_frame_count()
{
    const char *value = std::getenv("FLANN_SOAK_FRAMES");
    if (value == nullptr)
        return default_soak_frames;

    const auto frames = std::strtoull(value, nullptr, 10);
    return frames == 0 ? default_soak_frames : static_cast<std::size_t>(frames);
}

double milliseconds(Clock::duration duration)
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

double percentile(std::vector<double> samples, double fraction)
{
    std::sort(samples.begin(), samples.end());
    const auto rank =
        static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(samples.size())));
    return samples[std::max<std::size_t>(1, rank) - 1];
}

std::uint64_t resident_bytes()
{
#ifdef __linux__
    std::ifstream statm("/proc/self/statm");
    std::uint64_t total_pages = 0;
    std::uint64_t resident_pages = 0;
    if (statm >> total_pages >> resident_pages)
        return resident_pages * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
#endif
    return 0;
}

void report_progress(std::size_t completed, std::size_t total)
{
    if (total >= 100 && completed % std::max<std::size_t>(1, total / 10) == 0)
        std::clog << "soak progress: " << completed << '/' << total << " frames\n";
}

void set_soak_counters(benchmark::State &state, const std::vector<double> &frame_ms,
                       const std::vector<double> &build_ms, const std::vector<double> &search_ms,
                       double first_frame_ms, std::uint64_t rss_before, std::uint64_t rss_after)
{
    constexpr double bytes_per_mib = 1024.0 * 1024.0;
    state.counters["frames"] = static_cast<double>(frame_ms.size());
    state.counters["frames_per_second"] =
        benchmark::Counter(1.0, benchmark::Counter::kIsIterationInvariantRate);
    state.counters["first_frame_ms"] = first_frame_ms;
    state.counters["p50_ms"] = percentile(frame_ms, 0.50);
    state.counters["p95_ms"] = percentile(frame_ms, 0.95);
    state.counters["p99_ms"] = percentile(frame_ms, 0.99);
    state.counters["max_ms"] = *std::max_element(frame_ms.begin(), frame_ms.end());
    state.counters["build_p50_ms"] = percentile(build_ms, 0.50);
    state.counters["build_p99_ms"] = percentile(build_ms, 0.99);
    state.counters["search_p50_ms"] = percentile(search_ms, 0.50);
    state.counters["search_p99_ms"] = percentile(search_ms, 0.99);
    state.counters["rss_delta_mib"] = static_cast<double>(static_cast<std::int64_t>(rss_after) -
                                                          static_cast<std::int64_t>(rss_before)) /
                                      bytes_per_mib;
}

void cpu_stream_soak(benchmark::State &state)
{
    const auto source_frames = make_stream_frames(soak_point_count);
    std::vector<float> input_slot(soak_point_count * dimensions);
    SearchOutput output(soak_point_count, soak_neighbor_count);
    const flann::SearchParams params(-1);

    const auto first_start = Clock::now();
    std::copy(source_frames.front().begin(), source_frames.front().end(), input_slot.begin());
    auto input = as_matrix(input_slot);
    auto first_index = make_cpu_index(input);
    first_index->knnSearch(input, output.index_matrix, output.distance_matrix, soak_neighbor_count,
                           params);
    first_index.reset();
    const double first_frame_ms = milliseconds(Clock::now() - first_start);

    std::vector<double> frame_ms;
    std::vector<double> build_ms;
    std::vector<double> search_ms;
    frame_ms.reserve(state.max_iterations);
    build_ms.reserve(state.max_iterations);
    search_ms.reserve(state.max_iterations);
    const auto rss_before = resident_bytes();
    std::size_t frame = 0;
    for (auto _ : state)
    {
        const auto frame_start = Clock::now();
        std::copy(source_frames[frame].begin(), source_frames[frame].end(), input_slot.begin());
        input = as_matrix(input_slot);
        const auto build_start = Clock::now();
        auto index = make_cpu_index(input);
        const auto build_end = Clock::now();
        index->knnSearch(input, output.index_matrix, output.distance_matrix, soak_neighbor_count,
                         params);
        const auto search_end = Clock::now();
        index.reset();
        const auto frame_end = Clock::now();

        const double elapsed_seconds =
            std::chrono::duration<double>(frame_end - frame_start).count();
        state.SetIterationTime(elapsed_seconds);
        frame_ms.push_back(elapsed_seconds * 1000.0);
        build_ms.push_back(milliseconds(build_end - build_start));
        search_ms.push_back(milliseconds(search_end - build_end));
        benchmark::DoNotOptimize(output.indices.data());
        frame = (frame + 1) % source_frames.size();
        report_progress(frame_ms.size(), state.max_iterations);
    }
    set_soak_counters(state, frame_ms, build_ms, search_ms, first_frame_ms, rss_before,
                      resident_bytes());
}

void oneapi_stream_soak(benchmark::State &state)
{
    const auto source_frames = make_stream_frames(soak_point_count);
    sycl::queue queue{sycl::gpu_selector_v};
    SharedUsmBuffer<float> input_slot(soak_point_count * dimensions, queue);
    SharedUsmBuffer<int> indices(soak_point_count * soak_neighbor_count, queue);
    SharedUsmBuffer<float> distances(soak_point_count * soak_neighbor_count, queue);
    flann::Matrix<float> input(input_slot.data(), soak_point_count, dimensions);
    flann::Matrix<int> index_output(indices.data(), soak_point_count, soak_neighbor_count);
    flann::Matrix<float> distance_output(distances.data(), soak_point_count, soak_neighbor_count);
    flann::SearchParams params(-1);
    params.matrices_in_gpu_ram = true;

    auto validation_frame = source_frames.front();
    auto host_input = as_matrix(validation_frame);
    auto cpu_index = make_cpu_index(host_input);
    SearchOutput expected(soak_point_count, soak_neighbor_count);
    SearchOutput actual(soak_point_count, soak_neighbor_count);
    const flann::SearchParams cpu_params(-1);
    cpu_index->knnSearch(host_input, expected.index_matrix, expected.distance_matrix,
                         soak_neighbor_count, cpu_params);

    const auto first_start = Clock::now();
    std::copy(validation_frame.begin(), validation_frame.end(), input_slot.data());
    auto validation_index = make_oneapi_index(input, queue);
    validation_index->knnSearch(input, index_output, distance_output, soak_neighbor_count, params);
    validation_index.reset();
    const double first_frame_ms = milliseconds(Clock::now() - first_start);
    std::copy(indices.data(), indices.data() + actual.indices.size(), actual.indices.begin());
    std::copy(distances.data(), distances.data() + actual.distances.size(),
              actual.distances.begin());
    verify_results(expected, actual);
    cpu_index.reset();

    std::vector<double> frame_ms;
    std::vector<double> build_ms;
    std::vector<double> search_ms;
    frame_ms.reserve(state.max_iterations);
    build_ms.reserve(state.max_iterations);
    search_ms.reserve(state.max_iterations);
    const auto rss_before = resident_bytes();
    std::size_t frame = 0;
    for (auto _ : state)
    {
        const auto frame_start = Clock::now();
        std::copy(source_frames[frame].begin(), source_frames[frame].end(), input_slot.data());
        const auto build_start = Clock::now();
        auto index = make_oneapi_index(input, queue);
        const auto build_end = Clock::now();
        index->knnSearch(input, index_output, distance_output, soak_neighbor_count, params);
        const auto search_end = Clock::now();
        index.reset();
        const auto frame_end = Clock::now();

        const double elapsed_seconds =
            std::chrono::duration<double>(frame_end - frame_start).count();
        state.SetIterationTime(elapsed_seconds);
        frame_ms.push_back(elapsed_seconds * 1000.0);
        build_ms.push_back(milliseconds(build_end - build_start));
        search_ms.push_back(milliseconds(search_end - build_end));
        benchmark::DoNotOptimize(indices.data());
        frame = (frame + 1) % source_frames.size();
        report_progress(frame_ms.size(), state.max_iterations);
    }
    set_soak_counters(state, frame_ms, build_ms, search_ms, first_frame_ms, rss_before,
                      resident_bytes());
}
} // namespace

BENCHMARK(cpu_stream_soak)
    ->Iterations(soak_frame_count())
    ->UseManualTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_stream_soak)
    ->Iterations(soak_frame_count())
    ->UseManualTime()
    ->Unit(benchmark::kMillisecond);

BENCHMARK_MAIN();