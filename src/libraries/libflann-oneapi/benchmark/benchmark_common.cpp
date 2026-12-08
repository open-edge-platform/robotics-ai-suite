#include "benchmark_common.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace flann_benchmark
{
std::vector<float> make_points(std::size_t count, std::uint32_t seed)
{
    std::mt19937 generator(seed);
    std::uniform_real_distribution<float> distribution(-coordinate_extent / 2.0f,
                                                       coordinate_extent / 2.0f);
    std::vector<float> points(count * dimensions);
    std::generate(points.begin(), points.end(), [&] { return distribution(generator); });
    return points;
}

std::vector<std::vector<float>> make_stream_frames(std::size_t count)
{
    auto base = make_points(count, 0x4f1a2b3cU);
    std::vector<std::vector<float>> frames(stream_frame_count, base);
    for (std::size_t frame = 0; frame < frames.size(); ++frame)
    {
        const float translation = 0.25f * static_cast<float>(frame);
        for (std::size_t point = 0; point < count; ++point)
        {
            frames[frame][point * dimensions] += translation;
            frames[frame][point * dimensions + 1] -= translation * 0.5f;
        }
    }
    return frames;
}

flann::Matrix<float> as_matrix(std::vector<float> &points)
{
    return {points.data(), points.size() / dimensions, dimensions};
}

SearchOutput::SearchOutput(std::size_t query_count, std::size_t neighbor_count)
    : indices(query_count * neighbor_count), distances(query_count * neighbor_count),
      index_matrix(indices.data(), query_count, neighbor_count),
      distance_matrix(distances.data(), query_count, neighbor_count)
{
}

std::unique_ptr<CpuIndex> make_cpu_index(flann::Matrix<float> dataset)
{
    auto index = std::make_unique<CpuIndex>(dataset, flann::KDTreeSingleIndexParams(leaf_max_size));
    index->buildIndex();
    return index;
}

std::unique_ptr<OneAPIIndex> make_oneapi_index(flann::Matrix<float> dataset)
{
    auto index =
        std::make_unique<OneAPIIndex>(dataset, flann::KDTreeOneAPI3dIndexParams(leaf_max_size));
    index->buildIndex();
    return index;
}

std::unique_ptr<OneAPIIndex> make_oneapi_index(flann::Matrix<float> dataset, sycl::queue &queue)
{
    auto index = std::make_unique<OneAPIIndex>(dataset, queue,
                                               flann::KDTreeOneAPI3dIndexParams(leaf_max_size));
    index->buildIndex();
    return index;
}

void verify_results(const SearchOutput &expected, const SearchOutput &actual)
{
    if (expected.index_matrix.rows != actual.index_matrix.rows ||
        expected.index_matrix.cols != actual.index_matrix.cols ||
        expected.distances.size() != actual.distances.size())
        throw std::runtime_error("CPU and oneAPI kNN result sizes differ");

    for (std::size_t row = 0; row < expected.index_matrix.rows; ++row)
    {
        const auto row_offset = row * expected.index_matrix.cols;
        std::vector<float> expected_distances(expected.distances.begin() + row_offset,
                                              expected.distances.begin() + row_offset +
                                                  expected.index_matrix.cols);
        std::vector<float> actual_distances(actual.distances.begin() + row_offset,
                                            actual.distances.begin() + row_offset +
                                                actual.index_matrix.cols);
        std::sort(expected_distances.begin(), expected_distances.end());
        std::sort(actual_distances.begin(), actual_distances.end());
        for (std::size_t index = 0; index < expected_distances.size(); ++index)
        {
            const float tolerance = 1.0e-3f * std::max(1.0f, std::abs(expected_distances[index]));
            if (std::abs(expected_distances[index] - actual_distances[index]) > tolerance)
                throw std::runtime_error("CPU and oneAPI kNN distances differ");
        }
    }
}

void verify_radius_results(const RadiusOutput &expected, const RadiusOutput &actual)
{
    if (expected.indices.size() != actual.indices.size() ||
        expected.distances.size() != actual.distances.size())
        throw std::runtime_error("CPU and oneAPI radius row counts differ");

    for (std::size_t row = 0; row < expected.indices.size(); ++row)
    {
        if (expected.indices[row].size() != actual.indices[row].size() ||
            expected.distances[row].size() != actual.distances[row].size())
            throw std::runtime_error("CPU and oneAPI radius neighbor counts differ");

        auto expected_distances = expected.distances[row];
        auto actual_distances = actual.distances[row];
        std::sort(expected_distances.begin(), expected_distances.end());
        std::sort(actual_distances.begin(), actual_distances.end());
        for (std::size_t index = 0; index < expected_distances.size(); ++index)
        {
            const float tolerance = 1.0e-3f * std::max(1.0f, std::abs(expected_distances[index]));
            if (std::abs(expected_distances[index] - actual_distances[index]) > tolerance)
                throw std::runtime_error("CPU and oneAPI radius distances differ");
        }
    }
}

float radius_for_density(std::size_t dataset_size, std::size_t max_neighbors)
{
    constexpr double pi = 3.14159265358979323846;
    const double volume =
        static_cast<double>(coordinate_extent) * coordinate_extent * coordinate_extent;
    const double desired_candidates = static_cast<double>(max_neighbors) * 4.0;
    const double euclidean_radius =
        std::cbrt(desired_candidates * volume / (dataset_size * (4.0 / 3.0) * pi));
    return static_cast<float>(euclidean_radius * euclidean_radius);
}

void set_radius_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                         std::size_t max_neighbors, float radius)
{
    state.counters["dataset_points"] = static_cast<double>(dataset_size);
    state.counters["query_points"] = static_cast<double>(query_count);
    state.counters["max_neighbors"] = static_cast<double>(max_neighbors);
    state.counters["squared_radius"] = radius;
    state.counters["queries_per_second"] = benchmark::Counter(
        static_cast<double>(query_count), benchmark::Counter::kIsIterationInvariantRate);
}

void set_search_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                         std::size_t neighbor_count)
{
    state.counters["dataset_points"] = static_cast<double>(dataset_size);
    state.counters["query_points"] = static_cast<double>(query_count);
    state.counters["k"] = static_cast<double>(neighbor_count);
    state.counters["queries_per_second"] = benchmark::Counter(
        static_cast<double>(query_count), benchmark::Counter::kIsIterationInvariantRate);
}

void set_pipeline_counters(benchmark::State &state, std::size_t point_count,
                           std::size_t neighbor_count, double ingest_seconds, double build_seconds,
                           double search_seconds, double teardown_seconds)
{
    const double iterations = static_cast<double>(state.iterations());
    state.counters["points_per_frame"] = static_cast<double>(point_count);
    state.counters["k"] = static_cast<double>(neighbor_count);
    state.counters["frames_per_second"] =
        benchmark::Counter(1.0, benchmark::Counter::kIsIterationInvariantRate);
    state.counters["ingest_ms"] = ingest_seconds * 1000.0 / iterations;
    state.counters["build_ms"] = build_seconds * 1000.0 / iterations;
    state.counters["search_ms"] = search_seconds * 1000.0 / iterations;
    state.counters["teardown_ms"] = teardown_seconds * 1000.0 / iterations;
    state.SetBytesProcessed(state.iterations() *
                            static_cast<std::int64_t>(point_count * dimensions * sizeof(float)));
}

void set_reuse_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                        std::size_t neighbor_count, std::size_t reuse_count, double ingest_seconds,
                        double build_seconds, double search_seconds, double teardown_seconds)
{
    const double iterations = static_cast<double>(state.iterations());
    const double batches = iterations * static_cast<double>(reuse_count);
    state.counters["dataset_points"] = static_cast<double>(dataset_size);
    state.counters["query_points"] = static_cast<double>(query_count);
    state.counters["k"] = static_cast<double>(neighbor_count);
    state.counters["reuse"] = static_cast<double>(reuse_count);
    state.counters["query_batches_per_second"] = benchmark::Counter(
        static_cast<double>(reuse_count), benchmark::Counter::kIsIterationInvariantRate);
    state.counters["queries_per_second"] =
        benchmark::Counter(static_cast<double>(reuse_count * query_count),
                           benchmark::Counter::kIsIterationInvariantRate);
    state.counters["ingest_ms_per_batch"] = ingest_seconds * 1000.0 / batches;
    state.counters["build_ms_per_cycle"] = build_seconds * 1000.0 / iterations;
    state.counters["search_ms_per_batch"] = search_seconds * 1000.0 / batches;
    state.counters["teardown_ms_per_cycle"] = teardown_seconds * 1000.0 / iterations;
}
} // namespace flann_benchmark