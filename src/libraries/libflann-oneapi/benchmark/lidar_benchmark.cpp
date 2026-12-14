#include "benchmark_common.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

namespace
{
using namespace flann_benchmark;

constexpr std::size_t lidar_ring_count = 64;
constexpr float lidar_sensor_height = 1.8f;
constexpr std::size_t lidar_max_neighbors = 32;
constexpr std::size_t dbscan_max_neighbors = 128;
constexpr std::size_t dbscan_min_points = 8;
constexpr float near_range_limit = 10.0f;
constexpr float middle_range_limit = 35.0f;

enum class RangeBand : std::size_t
{
    near = 0,
    middle = 1,
    far = 2
};

struct LidarScene
{
    std::vector<float> points;
    std::array<std::vector<float>, 3> points_by_band;
    std::array<std::vector<std::size_t>, 3> indices_by_band;
};

struct ClusterResult
{
    std::vector<int> canonical_labels;
    std::size_t cluster_count = 0;
    std::size_t core_points = 0;
    std::size_t noise_points = 0;
};

struct ResidentRadiusOutput
{
    ResidentRadiusOutput(std::size_t query_count, sycl::queue &queue,
                         std::size_t neighbor_capacity = dbscan_max_neighbors)
        : queries(query_count * dimensions, queue), indices(query_count * neighbor_capacity, queue),
          counts(query_count, queue), distance_scratch(query_count * neighbor_capacity, queue),
          query_matrix(queries.data(), query_count, dimensions),
          index_matrix(indices.data(), query_count, neighbor_capacity),
          count_matrix(counts.data(), query_count, 1),
          distance_matrix(distance_scratch.data(), query_count, neighbor_capacity),
          neighbor_capacity(neighbor_capacity)
    {
    }

    SharedUsmBuffer<float> queries;
    SharedUsmBuffer<int> indices;
    SharedUsmBuffer<int> counts;
    SharedUsmBuffer<float> distance_scratch;
    flann::Matrix<float> query_matrix;
    flann::Matrix<int> index_matrix;
    flann::Matrix<int> count_matrix;
    flann::Matrix<float> distance_matrix;
    std::size_t neighbor_capacity;
};

float angular_distance(float left, float right)
{
    constexpr float pi = 3.14159265358979323846f;
    const float difference = std::abs(left - right);
    return std::min(difference, 2.0f * pi - difference);
}

LidarScene make_lidar_scene(std::size_t point_count)
{
    constexpr float pi = 3.14159265358979323846f;
    constexpr float minimum_elevation = -24.9f * pi / 180.0f;
    constexpr float maximum_elevation = 2.0f * pi / 180.0f;
    const std::size_t azimuth_count = (point_count + lidar_ring_count - 1) / lidar_ring_count;
    const std::array<float, 3> object_azimuths = {-1.2f, 0.35f, 2.1f};
    const std::array<float, 3> object_ranges = {10.0f, 27.0f, 44.0f};
    const std::array<float, 3> object_half_widths = {0.10f, 0.08f, 0.06f};
    std::mt19937 generator(0x71da4f2bU);
    std::normal_distribution<float> unit_noise(0.0f, 1.0f);
    LidarScene scene;
    scene.points.reserve(point_count * dimensions);

    for (std::size_t point = 0; point < point_count; ++point)
    {
        const std::size_t ring = point % lidar_ring_count;
        const std::size_t azimuth_index = point / lidar_ring_count;
        const float elevation = minimum_elevation + (maximum_elevation - minimum_elevation) *
                                                        static_cast<float>(ring) /
                                                        static_cast<float>(lidar_ring_count - 1);
        const float azimuth =
            -pi + 2.0f * pi * static_cast<float>(azimuth_index) / static_cast<float>(azimuth_count);
        const float cosine_elevation = std::cos(elevation);
        const float sine_elevation = std::sin(elevation);
        float slant_range =
            (65.0f + 12.0f * std::sin(3.0f * azimuth) + 6.0f * std::cos(5.0f * azimuth)) /
            cosine_elevation;

        if (sine_elevation < -0.01f)
        {
            const float ground_range = -lidar_sensor_height / sine_elevation;
            if (ground_range > 2.0f)
                slant_range = std::min(slant_range, ground_range);
        }

        for (std::size_t object = 0; object < object_ranges.size(); ++object)
        {
            if (angular_distance(azimuth, object_azimuths[object]) > object_half_widths[object])
                continue;
            const float object_range = object_ranges[object] / cosine_elevation;
            const float object_height = object_range * sine_elevation;
            if (object_height >= -lidar_sensor_height && object_height <= 2.5f)
                slant_range = std::min(slant_range, object_range);
        }

        slant_range += (0.02f + 0.001f * slant_range) * unit_noise(generator);
        const float horizontal_range = slant_range * cosine_elevation;
        const std::array<float, dimensions> coordinates = {horizontal_range * std::cos(azimuth),
                                                           horizontal_range * std::sin(azimuth),
                                                           slant_range * sine_elevation};
        scene.points.insert(scene.points.end(), coordinates.begin(), coordinates.end());

        const std::size_t band =
            horizontal_range < near_range_limit     ? static_cast<std::size_t>(RangeBand::near)
            : horizontal_range < middle_range_limit ? static_cast<std::size_t>(RangeBand::middle)
                                                    : static_cast<std::size_t>(RangeBand::far);
        scene.points_by_band[band].insert(scene.points_by_band[band].end(), coordinates.begin(),
                                          coordinates.end());
        scene.indices_by_band[band].push_back(point);
    }
    return scene;
}

LidarScene make_dbscan_scene(std::size_t point_count)
{
    const std::size_t noise_count = std::max<std::size_t>(1, point_count / 100);
    auto scene = make_lidar_scene(point_count - noise_count);
    for (std::size_t noise = 0; noise < noise_count; ++noise)
    {
        const std::array<float, dimensions> coordinates = {
            200.0f + 5.0f * static_cast<float>(noise % 100),
            200.0f + 5.0f * static_cast<float>(noise / 100), 4.0f};
        const std::size_t point = scene.points.size() / dimensions;
        scene.points.insert(scene.points.end(), coordinates.begin(), coordinates.end());
        scene.points_by_band[static_cast<std::size_t>(RangeBand::far)].insert(
            scene.points_by_band[static_cast<std::size_t>(RangeBand::far)].end(),
            coordinates.begin(), coordinates.end());
        scene.indices_by_band[static_cast<std::size_t>(RangeBand::far)].push_back(point);
    }
    return scene;
}

void transform_scene_points(std::vector<float> &points, float angle, float vertical_offset)
{
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    for (std::size_t point = 0; point < points.size() / dimensions; ++point)
    {
        const float x = points[point * dimensions];
        const float y = points[point * dimensions + 1];
        points[point * dimensions] = cosine * x - sine * y;
        points[point * dimensions + 1] = sine * x + cosine * y;
        points[point * dimensions + 2] += vertical_offset;
    }
}

std::vector<LidarScene> make_dbscan_frames(std::size_t point_count)
{
    const auto base = make_dbscan_scene(point_count);
    std::vector<LidarScene> frames(stream_frame_count, base);
    for (std::size_t frame = 0; frame < frames.size(); ++frame)
    {
        const float angle = 0.01f * static_cast<float>(frame);
        const float vertical_offset = 0.02f * static_cast<float>(frame);
        transform_scene_points(frames[frame].points, angle, vertical_offset);
        for (auto &band : frames[frame].points_by_band)
            transform_scene_points(band, angle, vertical_offset);
    }
    return frames;
}

std::vector<float> make_band_queries(const std::vector<float> &band_points, std::size_t query_count)
{
    const std::size_t available_points = band_points.size() / dimensions;
    if (available_points == 0)
        throw std::runtime_error("LiDAR range band contains no points");

    std::vector<float> queries(query_count * dimensions);
    for (std::size_t query = 0; query < query_count; ++query)
    {
        const std::size_t source = (query * available_points / query_count) % available_points;
        std::copy_n(band_points.data() + source * dimensions, dimensions,
                    queries.data() + query * dimensions);
    }
    return queries;
}

float squared_radius(RangeBand band)
{
    constexpr std::array<float, 3> radii = {0.5f, 1.0f, 2.0f};
    const float radius = radii[static_cast<std::size_t>(band)];
    return radius * radius;
}

double average_neighbors(const RadiusOutput &output)
{
    std::size_t total = 0;
    for (const auto &row : output.indices)
        total += row.size();
    return static_cast<double>(total) / static_cast<double>(output.indices.size());
}

std::size_t total_neighbors(const RadiusOutput &output)
{
    std::size_t total = 0;
    for (const auto &row : output.indices)
        total += row.size();
    return total;
}

void set_lidar_counters(benchmark::State &state, RangeBand band, std::size_t dataset_size,
                        std::size_t query_count, std::size_t band_points,
                        double neighbors_per_query)
{
    set_radius_counters(state, dataset_size, query_count, lidar_max_neighbors,
                        squared_radius(band));
    state.counters["range_band"] = static_cast<double>(band);
    state.counters["band_points"] = static_cast<double>(band_points);
    state.counters["neighbors_per_query"] = neighbors_per_query;
}

void cpu_lidar_radius(benchmark::State &state, RangeBand band, bool full_band = false)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto scene = make_lidar_scene(dataset_size);
    const auto band_index = static_cast<std::size_t>(band);
    const auto band_points = scene.points_by_band[band_index].size() / dimensions;
    const auto query_count = full_band ? band_points : static_cast<std::size_t>(state.range(1));
    auto query_storage = make_band_queries(scene.points_by_band[band_index], query_count);
    auto dataset = as_matrix(scene.points);
    auto queries = as_matrix(query_storage);
    auto index = make_cpu_index(dataset);
    RadiusOutput output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(lidar_max_neighbors);
    index->radiusSearch(queries, output.indices, output.distances, squared_radius(band), params);

    for (auto _ : state)
    {
        index->radiusSearch(queries, output.indices, output.distances, squared_radius(band),
                            params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_lidar_counters(state, band, dataset_size, query_count, band_points,
                       average_neighbors(output));
}

void oneapi_lidar_radius(benchmark::State &state, RangeBand band, bool full_band = false)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto scene = make_lidar_scene(dataset_size);
    const auto band_index = static_cast<std::size_t>(band);
    const auto band_points = scene.points_by_band[band_index].size() / dimensions;
    const auto query_count = full_band ? band_points : static_cast<std::size_t>(state.range(1));
    auto query_storage = make_band_queries(scene.points_by_band[band_index], query_count);
    auto dataset = as_matrix(scene.points);
    auto queries = as_matrix(query_storage);
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    RadiusOutput expected;
    RadiusOutput output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(lidar_max_neighbors);
    cpu_index->radiusSearch(queries, expected.indices, expected.distances, squared_radius(band),
                            params);
    oneapi_index->radiusSearch(queries, output.indices, output.distances, squared_radius(band),
                               params);
    verify_radius_results(expected, output);

    for (auto _ : state)
    {
        oneapi_index->radiusSearch(queries, output.indices, output.distances, squared_radius(band),
                                   params);
        benchmark::DoNotOptimize(output.indices.data());
    }
    set_lidar_counters(state, band, dataset_size, query_count, band_points,
                       average_neighbors(output));
}

void cpu_lidar_radius_near(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::near);
}

void cpu_lidar_radius_middle(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::middle);
}

void cpu_lidar_radius_far(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::far);
}

void oneapi_lidar_radius_near(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::near);
}

void oneapi_lidar_radius_middle(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::middle);
}

void oneapi_lidar_radius_far(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::far);
}

void cpu_lidar_radius_near_full(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::near, true);
}

void cpu_lidar_radius_middle_full(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::middle, true);
}

void cpu_lidar_radius_far_full(benchmark::State &state)
{
    cpu_lidar_radius(state, RangeBand::far, true);
}

void oneapi_lidar_radius_near_full(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::near, true);
}

void oneapi_lidar_radius_middle_full(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::middle, true);
}

void oneapi_lidar_radius_far_full(benchmark::State &state)
{
    oneapi_lidar_radius(state, RangeBand::far, true);
}

void set_adaptive_frame_counters(benchmark::State &state, const LidarScene &scene,
                                 const std::array<RadiusOutput, 3> &output)
{
    std::size_t neighbor_count = 0;
    for (const auto &band_output : output)
        neighbor_count += total_neighbors(band_output);
    const auto point_count = scene.points.size() / dimensions;
    state.counters["dataset_points"] = static_cast<double>(point_count);
    state.counters["query_points"] = static_cast<double>(point_count);
    state.counters["search_calls"] = 3.0;
    state.counters["max_neighbors"] = static_cast<double>(lidar_max_neighbors);
    state.counters["neighbors_per_query"] =
        static_cast<double>(neighbor_count) / static_cast<double>(point_count);
    state.counters["queries_per_second"] = benchmark::Counter(
        static_cast<double>(point_count), benchmark::Counter::kIsIterationInvariantRate);
}

void cpu_lidar_adaptive_frame(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto scene = make_lidar_scene(dataset_size);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> queries = {as_matrix(scene.points_by_band[0]),
                                                   as_matrix(scene.points_by_band[1]),
                                                   as_matrix(scene.points_by_band[2])};
    auto index = make_cpu_index(dataset);
    std::array<RadiusOutput, 3> output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(lidar_max_neighbors);
    for (std::size_t band = 0; band < output.size(); ++band)
        index->radiusSearch(queries[band], output[band].indices, output[band].distances,
                            squared_radius(static_cast<RangeBand>(band)), params);

    for (auto _ : state)
    {
        for (std::size_t band = 0; band < output.size(); ++band)
            index->radiusSearch(queries[band], output[band].indices, output[band].distances,
                                squared_radius(static_cast<RangeBand>(band)), params);
        benchmark::DoNotOptimize(output.data());
    }
    set_adaptive_frame_counters(state, scene, output);
}

void oneapi_lidar_adaptive_frame(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto scene = make_lidar_scene(dataset_size);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> queries = {as_matrix(scene.points_by_band[0]),
                                                   as_matrix(scene.points_by_band[1]),
                                                   as_matrix(scene.points_by_band[2])};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    std::array<RadiusOutput, 3> expected;
    std::array<RadiusOutput, 3> output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(lidar_max_neighbors);
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        const auto radius = squared_radius(static_cast<RangeBand>(band));
        cpu_index->radiusSearch(queries[band], expected[band].indices, expected[band].distances,
                                radius, params);
        oneapi_index->radiusSearch(queries[band], output[band].indices, output[band].distances,
                                   radius, params);
        verify_radius_results(expected[band], output[band]);
    }

    for (auto _ : state)
    {
        for (std::size_t band = 0; band < output.size(); ++band)
            oneapi_index->radiusSearch(queries[band], output[band].indices, output[band].distances,
                                       squared_radius(static_cast<RangeBand>(band)), params);
        benchmark::DoNotOptimize(output.data());
    }
    set_adaptive_frame_counters(state, scene, output);
}

std::vector<std::vector<int>> materialize_neighborhoods(const LidarScene &scene,
                                                        const std::array<RadiusOutput, 3> &output)
{
    std::vector<std::vector<int>> neighborhoods(scene.points.size() / dimensions);
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        if (scene.indices_by_band[band].size() != output[band].indices.size())
            throw std::runtime_error("LiDAR neighborhood rows do not match band points");
        for (std::size_t row = 0; row < output[band].indices.size(); ++row)
            neighborhoods[scene.indices_by_band[band][row]] = output[band].indices[row];
    }
    return neighborhoods;
}

std::vector<std::vector<int>> materialize_resident_neighborhoods(
    const LidarScene &scene, const std::array<std::unique_ptr<ResidentRadiusOutput>, 3> &output)
{
    std::vector<std::vector<int>> neighborhoods(scene.points.size() / dimensions);
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        const auto &band_output = *output[band];
        for (std::size_t row = 0; row < scene.indices_by_band[band].size(); ++row)
        {
            const int count = band_output.counts.data()[row];
            const int *first = band_output.indices.data() + row * band_output.neighbor_capacity;
            neighborhoods[scene.indices_by_band[band][row]] =
                std::vector<int>(first, first + count);
        }
    }
    return neighborhoods;
}

std::vector<std::vector<int>> materialize_resident_neighborhoods(const ResidentRadiusOutput &output)
{
    std::vector<std::vector<int>> neighborhoods(output.query_matrix.rows);
    for (std::size_t row = 0; row < neighborhoods.size(); ++row)
    {
        const int count = output.counts.data()[row];
        const int *first = output.indices.data() + row * output.neighbor_capacity;
        neighborhoods[row] = std::vector<int>(first, first + count);
    }
    return neighborhoods;
}

ClusterResult cluster_neighborhoods(const std::vector<std::vector<int>> &neighborhoods)
{
    constexpr int unvisited = -2;
    constexpr int noise = -1;
    std::vector<int> labels(neighborhoods.size(), unvisited);
    std::vector<std::size_t> frontier;
    std::vector<bool> queued(neighborhoods.size(), false);
    int cluster = 0;
    std::size_t core_points = 0;

    for (std::size_t point = 0; point < neighborhoods.size(); ++point)
    {
        if (labels[point] != unvisited)
            continue;
        if (neighborhoods[point].size() < dbscan_min_points)
        {
            labels[point] = noise;
            continue;
        }

        ++core_points;
        labels[point] = cluster;
        frontier.clear();
        std::fill(queued.begin(), queued.end(), false);
        for (const int neighbor : neighborhoods[point])
        {
            if (neighbor >= 0 && static_cast<std::size_t>(neighbor) < neighborhoods.size() &&
                !queued[neighbor])
            {
                frontier.push_back(static_cast<std::size_t>(neighbor));
                queued[neighbor] = true;
            }
        }

        for (std::size_t cursor = 0; cursor < frontier.size(); ++cursor)
        {
            const std::size_t candidate = frontier[cursor];
            if (labels[candidate] == noise)
                labels[candidate] = cluster;
            if (labels[candidate] != unvisited)
                continue;

            labels[candidate] = cluster;
            if (neighborhoods[candidate].size() < dbscan_min_points)
                continue;
            ++core_points;
            for (const int neighbor : neighborhoods[candidate])
            {
                if (neighbor >= 0 && static_cast<std::size_t>(neighbor) < neighborhoods.size() &&
                    !queued[neighbor])
                {
                    frontier.push_back(static_cast<std::size_t>(neighbor));
                    queued[neighbor] = true;
                }
            }
        }
        ++cluster;
    }

    std::vector<int> canonical_cluster(cluster, static_cast<int>(neighborhoods.size()));
    std::size_t noise_points = 0;
    for (std::size_t point = 0; point < labels.size(); ++point)
    {
        if (labels[point] == noise)
            ++noise_points;
        else
            canonical_cluster[labels[point]] =
                std::min(canonical_cluster[labels[point]], static_cast<int>(point));
    }
    for (int &label : labels)
    {
        if (label >= 0)
            label = canonical_cluster[label];
    }
    return {std::move(labels), static_cast<std::size_t>(cluster), core_points, noise_points};
}

void search_adaptive_neighborhoods(flann::NNIndex<Distance> &index,
                                   std::array<flann::Matrix<float>, 3> &queries,
                                   std::array<RadiusOutput, 3> &output,
                                   const flann::SearchParams &params)
{
    for (std::size_t band = 0; band < output.size(); ++band)
        index.radiusSearch(queries[band], output[band].indices, output[band].distances,
                           squared_radius(static_cast<RangeBand>(band)), params);
}

void search_resident_adaptive_neighborhoods(
    OneAPIIndex &index, std::array<std::unique_ptr<ResidentRadiusOutput>, 3> &output,
    const flann::SearchParams &params)
{
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        auto &band_output = *output[band];
        index.radiusSearchResident(band_output.query_matrix, band_output.index_matrix,
                                   band_output.count_matrix, band_output.distance_matrix,
                                   squared_radius(static_cast<RangeBand>(band)), params);
    }
}

void set_dbscan_counters(benchmark::State &state, const ClusterResult &result,
                         std::size_t point_count, double search_seconds, double cluster_seconds)
{
    const double iterations = static_cast<double>(state.iterations());
    state.counters["dataset_points"] = static_cast<double>(point_count);
    state.counters["query_points"] = static_cast<double>(point_count);
    state.counters["max_neighbors"] = static_cast<double>(dbscan_max_neighbors);
    state.counters["min_points"] = static_cast<double>(dbscan_min_points);
    state.counters["clusters"] = static_cast<double>(result.cluster_count);
    state.counters["core_points"] = static_cast<double>(result.core_points);
    state.counters["noise_points"] = static_cast<double>(result.noise_points);
    state.counters["search_ms"] = search_seconds * 1000.0 / iterations;
    state.counters["cluster_ms"] = cluster_seconds * 1000.0 / iterations;
    state.counters["frames_per_second"] =
        benchmark::Counter(1.0, benchmark::Counter::kIsIterationInvariantRate);
}

void set_dbscan_pipeline_counters(benchmark::State &state, const ClusterResult &result,
                                  std::size_t point_count, double ingest_seconds,
                                  double build_seconds, double search_seconds,
                                  double cluster_seconds, double teardown_seconds)
{
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
    const double iterations = static_cast<double>(state.iterations());
    state.counters["ingest_ms"] = ingest_seconds * 1000.0 / iterations;
    state.counters["build_ms"] = build_seconds * 1000.0 / iterations;
    state.counters["teardown_ms"] = teardown_seconds * 1000.0 / iterations;
    state.counters["source_frames"] = static_cast<double>(stream_frame_count);
}

void cpu_lidar_adaptive_dbscan(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> queries = {as_matrix(scene.points_by_band[0]),
                                                   as_matrix(scene.points_by_band[1]),
                                                   as_matrix(scene.points_by_band[2])};
    auto index = make_cpu_index(dataset);
    std::array<RadiusOutput, 3> output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    search_adaptive_neighborhoods(*index, queries, output, params);
    auto result = cluster_neighborhoods(materialize_neighborhoods(scene, output));
    double search_seconds = 0.0;
    double cluster_seconds = 0.0;

    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        search_adaptive_neighborhoods(*index, queries, output, params);
        const auto cluster_start = Clock::now();
        result = cluster_neighborhoods(materialize_neighborhoods(scene, output));
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
}

void oneapi_lidar_adaptive_dbscan(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> queries = {as_matrix(scene.points_by_band[0]),
                                                   as_matrix(scene.points_by_band[1]),
                                                   as_matrix(scene.points_by_band[2])};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset);
    std::array<RadiusOutput, 3> expected_output;
    std::array<RadiusOutput, 3> output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    search_adaptive_neighborhoods(*cpu_index, queries, expected_output, params);
    search_adaptive_neighborhoods(*oneapi_index, queries, output, params);
    for (std::size_t band = 0; band < output.size(); ++band)
        verify_radius_results(expected_output[band], output[band]);
    const auto expected = cluster_neighborhoods(materialize_neighborhoods(scene, expected_output));
    auto result = cluster_neighborhoods(materialize_neighborhoods(scene, output));
    if (expected.canonical_labels != result.canonical_labels ||
        expected.cluster_count != result.cluster_count ||
        expected.core_points != result.core_points || expected.noise_points != result.noise_points)
        throw std::runtime_error("CPU and oneAPI adaptive DBSCAN clusters differ");
    double search_seconds = 0.0;
    double cluster_seconds = 0.0;

    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        search_adaptive_neighborhoods(*oneapi_index, queries, output, params);
        const auto cluster_start = Clock::now();
        result = cluster_neighborhoods(materialize_neighborhoods(scene, output));
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
}

void oneapi_lidar_resident_dbscan(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> host_queries = {as_matrix(scene.points_by_band[0]),
                                                        as_matrix(scene.points_by_band[1]),
                                                        as_matrix(scene.points_by_band[2])};
    sycl::queue queue{sycl::gpu_selector_v};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset, queue);
    std::array<RadiusOutput, 3> expected_output;
    std::array<std::unique_ptr<ResidentRadiusOutput>, 3> output;
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        const std::size_t query_count = scene.indices_by_band[band].size();
        output[band] = std::make_unique<ResidentRadiusOutput>(query_count, queue);
        std::copy(scene.points_by_band[band].begin(), scene.points_by_band[band].end(),
                  output[band]->queries.data());
    }

    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    search_adaptive_neighborhoods(*cpu_index, host_queries, expected_output, params);
    params.matrices_in_gpu_ram = true;
    search_resident_adaptive_neighborhoods(*oneapi_index, output, params);
    const auto expected = cluster_neighborhoods(materialize_neighborhoods(scene, expected_output));
    auto result = cluster_neighborhoods(materialize_resident_neighborhoods(scene, output));
    if (expected.canonical_labels != result.canonical_labels ||
        expected.cluster_count != result.cluster_count ||
        expected.core_points != result.core_points || expected.noise_points != result.noise_points)
        throw std::runtime_error("CPU and resident oneAPI DBSCAN clusters differ");

    double search_seconds = 0.0;
    double cluster_seconds = 0.0;
    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        search_resident_adaptive_neighborhoods(*oneapi_index, output, params);
        const auto cluster_start = Clock::now();
        result = cluster_neighborhoods(materialize_resident_neighborhoods(scene, output));
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
}

void oneapi_lidar_per_query_radius_dbscan(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> host_queries = {as_matrix(scene.points_by_band[0]),
                                                        as_matrix(scene.points_by_band[1]),
                                                        as_matrix(scene.points_by_band[2])};
    sycl::queue queue{sycl::gpu_selector_v};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset, queue);
    std::array<RadiusOutput, 3> expected_output;
    ResidentRadiusOutput output(point_count, queue);
    SharedUsmBuffer<float> radii(point_count, queue);
    flann::Matrix<float> radius_matrix(radii.data(), point_count, 1);
    std::copy(scene.points.begin(), scene.points.end(), output.queries.data());
    for (std::size_t band = 0; band < scene.indices_by_band.size(); ++band)
    {
        for (const std::size_t point : scene.indices_by_band[band])
            radii.data()[point] = squared_radius(static_cast<RangeBand>(band));
    }

    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    search_adaptive_neighborhoods(*cpu_index, host_queries, expected_output, params);
    params.matrices_in_gpu_ram = true;
    oneapi_index->radiusSearchResident(output.query_matrix, output.index_matrix,
                                       output.count_matrix, output.distance_matrix, radius_matrix,
                                       params);
    const auto expected = cluster_neighborhoods(materialize_neighborhoods(scene, expected_output));
    auto result = cluster_neighborhoods(materialize_resident_neighborhoods(output));
    if (expected.canonical_labels != result.canonical_labels ||
        expected.cluster_count != result.cluster_count ||
        expected.core_points != result.core_points || expected.noise_points != result.noise_points)
        throw std::runtime_error("CPU and per-query-radius oneAPI DBSCAN clusters differ");

    double search_seconds = 0.0;
    double cluster_seconds = 0.0;
    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        oneapi_index->radiusSearchResident(output.query_matrix, output.index_matrix,
                                           output.count_matrix, output.distance_matrix,
                                           radius_matrix, params);
        const auto cluster_start = Clock::now();
        result = cluster_neighborhoods(materialize_resident_neighborhoods(output));
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
    state.counters["search_calls"] = 1.0;
}

std::size_t saturated_query_count(const std::vector<std::vector<int>> &neighborhoods,
                                  std::size_t neighbor_capacity)
{
    return static_cast<std::size_t>(std::count_if(neighborhoods.begin(), neighborhoods.end(),
                                                  [neighbor_capacity](const auto &row)
                                                  { return row.size() == neighbor_capacity; }));
}

std::size_t changed_label_count(const ClusterResult &reference, const ClusterResult &result)
{
    if (reference.canonical_labels.size() != result.canonical_labels.size())
        throw std::runtime_error("DBSCAN reference and result sizes differ");
    std::size_t changed = 0;
    for (std::size_t point = 0; point < result.canonical_labels.size(); ++point)
    {
        if (result.canonical_labels[point] != reference.canonical_labels[point])
            ++changed;
    }
    return changed;
}

void set_dbscan_cap_counters(benchmark::State &state, const ClusterResult &result,
                             const ClusterResult &reference, std::size_t point_count,
                             std::size_t neighbor_capacity, std::size_t saturated_queries,
                             double search_seconds, double cluster_seconds)
{
    set_dbscan_counters(state, result, point_count, search_seconds, cluster_seconds);
    state.counters["max_neighbors"] = static_cast<double>(neighbor_capacity);
    state.counters["saturated_queries"] = static_cast<double>(saturated_queries);
    state.counters["saturated_pct"] =
        100.0 * static_cast<double>(saturated_queries) / static_cast<double>(point_count);
    state.counters["labels_changed_vs_256"] =
        static_cast<double>(changed_label_count(reference, result));
    state.counters["reference_clusters"] = static_cast<double>(reference.cluster_count);
    state.counters["resident_output_mib"] =
        static_cast<double>(point_count *
                            (neighbor_capacity * (sizeof(int) + sizeof(float)) + sizeof(int))) /
        (1024.0 * 1024.0);
}

void cpu_lidar_dbscan_cap_sweep(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    const auto neighbor_capacity = static_cast<std::size_t>(state.range(1));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> queries = {as_matrix(scene.points_by_band[0]),
                                                   as_matrix(scene.points_by_band[1]),
                                                   as_matrix(scene.points_by_band[2])};
    auto index = make_cpu_index(dataset);

    flann::SearchParams reference_params(-1);
    reference_params.max_neighbors = 256;
    std::array<RadiusOutput, 3> reference_output;
    search_adaptive_neighborhoods(*index, queries, reference_output, reference_params);
    const auto reference =
        cluster_neighborhoods(materialize_neighborhoods(scene, reference_output));

    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(neighbor_capacity);
    std::array<RadiusOutput, 3> output;
    search_adaptive_neighborhoods(*index, queries, output, params);
    auto neighborhoods = materialize_neighborhoods(scene, output);
    auto result = cluster_neighborhoods(neighborhoods);
    double search_seconds = 0.0;
    double cluster_seconds = 0.0;

    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        search_adaptive_neighborhoods(*index, queries, output, params);
        const auto cluster_start = Clock::now();
        neighborhoods = materialize_neighborhoods(scene, output);
        result = cluster_neighborhoods(neighborhoods);
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_cap_counters(state, result, reference, point_count, neighbor_capacity,
                            saturated_query_count(neighborhoods, neighbor_capacity), search_seconds,
                            cluster_seconds);
}

void oneapi_lidar_dbscan_cap_sweep(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    const auto neighbor_capacity = static_cast<std::size_t>(state.range(1));
    auto scene = make_dbscan_scene(point_count);
    auto dataset = as_matrix(scene.points);
    std::array<flann::Matrix<float>, 3> host_queries = {as_matrix(scene.points_by_band[0]),
                                                        as_matrix(scene.points_by_band[1]),
                                                        as_matrix(scene.points_by_band[2])};
    sycl::queue queue{sycl::gpu_selector_v};
    auto cpu_index = make_cpu_index(dataset);
    auto oneapi_index = make_oneapi_index(dataset, queue);

    flann::SearchParams reference_params(-1);
    reference_params.max_neighbors = 256;
    std::array<RadiusOutput, 3> reference_output;
    search_adaptive_neighborhoods(*cpu_index, host_queries, reference_output, reference_params);
    const auto reference =
        cluster_neighborhoods(materialize_neighborhoods(scene, reference_output));

    flann::SearchParams cpu_params(-1);
    cpu_params.max_neighbors = static_cast<int>(neighbor_capacity);
    std::array<RadiusOutput, 3> expected_output;
    search_adaptive_neighborhoods(*cpu_index, host_queries, expected_output, cpu_params);
    const auto expected = cluster_neighborhoods(materialize_neighborhoods(scene, expected_output));

    std::array<std::unique_ptr<ResidentRadiusOutput>, 3> output;
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        output[band] = std::make_unique<ResidentRadiusOutput>(scene.indices_by_band[band].size(),
                                                              queue, neighbor_capacity);
        std::copy(scene.points_by_band[band].begin(), scene.points_by_band[band].end(),
                  output[band]->queries.data());
    }
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(neighbor_capacity);
    params.matrices_in_gpu_ram = true;
    search_resident_adaptive_neighborhoods(*oneapi_index, output, params);
    auto neighborhoods = materialize_resident_neighborhoods(scene, output);
    auto result = cluster_neighborhoods(neighborhoods);
    if (expected.canonical_labels != result.canonical_labels ||
        expected.cluster_count != result.cluster_count ||
        expected.core_points != result.core_points || expected.noise_points != result.noise_points)
        throw std::runtime_error("CPU and oneAPI DBSCAN cap-sweep clusters differ");

    double search_seconds = 0.0;
    double cluster_seconds = 0.0;
    for (auto _ : state)
    {
        const auto search_start = Clock::now();
        search_resident_adaptive_neighborhoods(*oneapi_index, output, params);
        const auto cluster_start = Clock::now();
        neighborhoods = materialize_resident_neighborhoods(scene, output);
        result = cluster_neighborhoods(neighborhoods);
        const auto cluster_end = Clock::now();
        search_seconds += std::chrono::duration<double>(cluster_start - search_start).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - cluster_start).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
    }
    set_dbscan_cap_counters(state, result, reference, point_count, neighbor_capacity,
                            saturated_query_count(neighborhoods, neighbor_capacity), search_seconds,
                            cluster_seconds);
}

void cpu_lidar_dbscan_pipeline(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    const auto source_frames = make_dbscan_frames(point_count);
    std::vector<float> input_slot(point_count * dimensions);
    std::array<std::vector<float>, 3> query_slots;
    for (std::size_t band = 0; band < query_slots.size(); ++band)
        query_slots[band].resize(source_frames.front().points_by_band[band].size());
    std::array<flann::Matrix<float>, 3> queries = {
        as_matrix(query_slots[0]), as_matrix(query_slots[1]), as_matrix(query_slots[2])};
    std::array<RadiusOutput, 3> output;
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    ClusterResult result;
    double ingest_seconds = 0.0;
    double build_seconds = 0.0;
    double search_seconds = 0.0;
    double cluster_seconds = 0.0;
    double teardown_seconds = 0.0;
    std::size_t frame = 0;

    for (auto _ : state)
    {
        const auto ingest_start = Clock::now();
        const auto &source = source_frames[frame];
        std::copy(source.points.begin(), source.points.end(), input_slot.begin());
        for (std::size_t band = 0; band < query_slots.size(); ++band)
            std::copy(source.points_by_band[band].begin(), source.points_by_band[band].end(),
                      query_slots[band].begin());
        const auto ingest_end = Clock::now();
        auto input = as_matrix(input_slot);
        auto index = make_cpu_index(input);
        const auto build_end = Clock::now();
        search_adaptive_neighborhoods(*index, queries, output, params);
        const auto search_end = Clock::now();
        result = cluster_neighborhoods(materialize_neighborhoods(source, output));
        const auto cluster_end = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();

        ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
        build_seconds += std::chrono::duration<double>(build_end - ingest_end).count();
        search_seconds += std::chrono::duration<double>(search_end - build_end).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - search_end).count();
        teardown_seconds += std::chrono::duration<double>(teardown_end - cluster_end).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
        frame = (frame + 1) % source_frames.size();
    }
    set_dbscan_pipeline_counters(state, result, point_count, ingest_seconds, build_seconds,
                                 search_seconds, cluster_seconds, teardown_seconds);
}

void oneapi_lidar_dbscan_pipeline(benchmark::State &state)
{
    using Clock = std::chrono::steady_clock;
    const auto point_count = static_cast<std::size_t>(state.range(0));
    auto source_frames = make_dbscan_frames(point_count);
    sycl::queue queue{sycl::gpu_selector_v};
    SharedUsmBuffer<float> input_slot(point_count * dimensions, queue);
    flann::Matrix<float> input(input_slot.data(), point_count, dimensions);
    std::array<std::unique_ptr<ResidentRadiusOutput>, 3> output;
    for (std::size_t band = 0; band < output.size(); ++band)
    {
        output[band] = std::make_unique<ResidentRadiusOutput>(
            source_frames.front().indices_by_band[band].size(), queue);
    }
    flann::SearchParams params(-1);
    params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    params.matrices_in_gpu_ram = true;

    flann::SearchParams cpu_params(-1);
    cpu_params.max_neighbors = static_cast<int>(dbscan_max_neighbors);
    ClusterResult result;
    for (auto &validation_scene : source_frames)
    {
        auto validation_points = validation_scene.points;
        auto validation_input = as_matrix(validation_points);
        std::array<flann::Matrix<float>, 3> validation_queries = {
            as_matrix(validation_scene.points_by_band[0]),
            as_matrix(validation_scene.points_by_band[1]),
            as_matrix(validation_scene.points_by_band[2])};
        auto cpu_index = make_cpu_index(validation_input);
        std::array<RadiusOutput, 3> expected_output;
        search_adaptive_neighborhoods(*cpu_index, validation_queries, expected_output, cpu_params);
        const auto expected =
            cluster_neighborhoods(materialize_neighborhoods(validation_scene, expected_output));
        std::copy(validation_scene.points.begin(), validation_scene.points.end(),
                  input_slot.data());
        for (std::size_t band = 0; band < output.size(); ++band)
        {
            std::copy(validation_scene.points_by_band[band].begin(),
                      validation_scene.points_by_band[band].end(), output[band]->queries.data());
        }
        auto validation_index = make_oneapi_index(input, queue);
        search_resident_adaptive_neighborhoods(*validation_index, output, params);
        result =
            cluster_neighborhoods(materialize_resident_neighborhoods(validation_scene, output));
        if (expected.canonical_labels != result.canonical_labels ||
            expected.cluster_count != result.cluster_count ||
            expected.core_points != result.core_points ||
            expected.noise_points != result.noise_points)
            throw std::runtime_error("CPU and oneAPI changing-frame DBSCAN clusters differ");
    }

    double ingest_seconds = 0.0;
    double build_seconds = 0.0;
    double search_seconds = 0.0;
    double cluster_seconds = 0.0;
    double teardown_seconds = 0.0;
    std::size_t frame = 0;
    for (auto _ : state)
    {
        const auto ingest_start = Clock::now();
        const auto &source = source_frames[frame];
        std::copy(source.points.begin(), source.points.end(), input_slot.data());
        for (std::size_t band = 0; band < output.size(); ++band)
        {
            std::copy(source.points_by_band[band].begin(), source.points_by_band[band].end(),
                      output[band]->queries.data());
        }
        const auto ingest_end = Clock::now();
        auto index = make_oneapi_index(input, queue);
        const auto build_end = Clock::now();
        search_resident_adaptive_neighborhoods(*index, output, params);
        const auto search_end = Clock::now();
        result = cluster_neighborhoods(materialize_resident_neighborhoods(source, output));
        const auto cluster_end = Clock::now();
        index.reset();
        const auto teardown_end = Clock::now();

        ingest_seconds += std::chrono::duration<double>(ingest_end - ingest_start).count();
        build_seconds += std::chrono::duration<double>(build_end - ingest_end).count();
        search_seconds += std::chrono::duration<double>(search_end - build_end).count();
        cluster_seconds += std::chrono::duration<double>(cluster_end - search_end).count();
        teardown_seconds += std::chrono::duration<double>(teardown_end - cluster_end).count();
        benchmark::DoNotOptimize(result.canonical_labels.data());
        frame = (frame + 1) % source_frames.size();
    }
    set_dbscan_pipeline_counters(state, result, point_count, ingest_seconds, build_seconds,
                                 search_seconds, cluster_seconds, teardown_seconds);
}

void lidar_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t query_count : {4096, 16384})
        benchmark->Args({100000, query_count});
    benchmark->Args({250000, 32768});
}

void full_band_arguments(benchmark::Benchmark *benchmark)
{
    benchmark->Arg(100000);
}

void dbscan_pipeline_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t point_count : {50000, 100000, 150000, 200000, 250000})
        benchmark->Arg(point_count);
}

void dbscan_cap_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t neighbor_capacity : {32, 64, 128, 256})
        benchmark->Args({100000, neighbor_capacity});
}
} // namespace

BENCHMARK(cpu_lidar_radius_near)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_radius_middle)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_radius_far)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_near)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_middle)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_far)
    ->Apply(lidar_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_radius_near_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_radius_middle_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_radius_far_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_near_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_middle_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_radius_far_full)
    ->Apply(full_band_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_adaptive_frame)->Arg(100000)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_adaptive_frame)->Arg(100000)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_adaptive_dbscan)
    ->Arg(100000)
    ->Arg(250000)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_adaptive_dbscan)
    ->Arg(100000)
    ->Arg(250000)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_resident_dbscan)
    ->Arg(100000)
    ->Arg(250000)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_per_query_radius_dbscan)
    ->Arg(100000)
    ->Arg(250000)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_dbscan_cap_sweep)
    ->Apply(dbscan_cap_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_dbscan_cap_sweep)
    ->Apply(dbscan_cap_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(cpu_lidar_dbscan_pipeline)
    ->Apply(dbscan_pipeline_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_lidar_dbscan_pipeline)
    ->Apply(dbscan_pipeline_arguments)
    ->UseRealTime()
    ->Unit(benchmark::kMillisecond);