#include <pcl/io/pcd_io.h>
#include <pcl/octree/octree_search.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../common/benchmark_harness.h"
#include <benchmark/benchmark.h>

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

struct OctreeComparisonData {
  PointCloud::Ptr reference{new PointCloud};
  PointCloud::Ptr queries{new PointCloud};
  float radius{1.0f};
  int k{6};
};

std::unique_ptr<OctreeComparisonData>
createSyntheticData(std::size_t num_reference,
                    std::size_t num_queries,
                    float radius = 1.0f,
                    int k = 6)
{
  auto data = std::make_unique<OctreeComparisonData>();
  data->reference = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_reference, 42, 50.0f);
  data->queries = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_queries, 1337, 50.0f);
  data->radius = radius;
  data->k = k;
  return data;
}

std::unique_ptr<OctreeComparisonData>
loadFileData(const std::string& reference_file,
             const std::string& query_file,
             float radius = 1.0f,
             int k = 6)
{
  auto data = std::make_unique<OctreeComparisonData>();
  if (pcl::io::loadPCDFile(reference_file, *data->reference) < 0 ||
      pcl::io::loadPCDFile(query_file, *data->queries) < 0)
    throw std::runtime_error("Failed to load octree benchmark input PCD files");
  data->radius = radius;
  data->k = k;
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baselines (pcl::octree::OctreePointCloudSearch)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_RadiusSearch(benchmark::State& state, OctreeComparisonData& data)
{
  float resolution = 1.0f;
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree(resolution);
  octree.setInputCloud(data.reference);
  octree.addPointsFromInputCloud();

  std::vector<int> pointIdxRadiusSearch;
  std::vector<float> pointRadiusSquaredDistance;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    for (std::size_t i = 0; i < data.queries->size(); ++i) {
      octree.radiusSearch((*data.queries)[i],
                          data.radius,
                          pointIdxRadiusSearch,
                          pointRadiusSquaredDistance,
                          128);
    }
    benchmark::DoNotOptimize(pointIdxRadiusSearch.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_ClassicalCPU_ApproxNearestSearch(benchmark::State& state, OctreeComparisonData& data)
{
  float resolution = 1.0f;
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree(resolution);
  octree.setInputCloud(data.reference);
  octree.addPointsFromInputCloud();

  int approx_idx = -1;
  float approx_dist = 0.0f;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    for (std::size_t i = 0; i < data.queries->size(); ++i) {
      octree.approxNearestSearch((*data.queries)[i], approx_idx, approx_dist);
    }
    benchmark::DoNotOptimize(approx_idx);
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_ClassicalCPU_KnnSearch(benchmark::State& state, OctreeComparisonData& data)
{
  float resolution = 1.0f;
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree(resolution);
  octree.setInputCloud(data.reference);
  octree.addPointsFromInputCloud();

  std::vector<int> pointIdxNKNSearch;
  std::vector<float> pointNKNSquaredDistance;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    for (std::size_t i = 0; i < data.queries->size(); ++i) {
      octree.nearestKSearch(
          (*data.queries)[i], data.k, pointIdxNKNSearch, pointNKNSquaredDistance);
    }
    benchmark::DoNotOptimize(pointIdxNKNSearch.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

// ---------------------------------------------------------------------------
// 2. oneAPI Multi-Device (Device-Resident)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_RadiusSearch(benchmark::State& state,
                                      OctreeComparisonData& data,
                                      sycl::queue& queue)
{
  state.PauseTiming();
  pcl::oneapi::Octree::PointCloud device_reference(data.reference->size(), &queue);
  device_reference.upload(data.reference->points);

  pcl::oneapi::Octree::Queries device_queries(data.queries->size(), &queue);
  device_queries.upload(data.queries->points);

  pcl::oneapi::Octree octree;
  octree.setQueue(queue);
  octree.setCloud(device_reference);
  octree.build();

  constexpr int max_results = 128;
  pcl::oneapi::NeighborIndices results;
  octree.radiusSearch(device_queries, data.radius, max_results, results);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    octree.radiusSearch(device_queries, data.radius, max_results, results);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(results.data.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_OneAPI_DeviceResident_ApproxNearestSearch(benchmark::State& state,
                                             OctreeComparisonData& data,
                                             sycl::queue& queue)
{
  state.PauseTiming();
  pcl::oneapi::Octree::PointCloud device_reference(data.reference->size(), &queue);
  device_reference.upload(data.reference->points);

  pcl::oneapi::Octree::Queries device_queries(data.queries->size(), &queue);
  device_queries.upload(data.queries->points);

  pcl::oneapi::Octree octree;
  octree.setQueue(queue);
  octree.setCloud(device_reference);
  octree.build();

  pcl::oneapi::NeighborIndices results;
  pcl::oneapi::Octree::ResultSqrDists distances;
  octree.approxNearestSearch(device_queries, results, distances);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    octree.approxNearestSearch(device_queries, results, distances);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(results.data.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_OneAPI_DeviceResident_KnnSearch(benchmark::State& state,
                                   OctreeComparisonData& data,
                                   sycl::queue& queue)
{
  state.PauseTiming();
  pcl::oneapi::Octree::PointCloud device_reference(data.reference->size(), &queue);
  device_reference.upload(data.reference->points);

  pcl::oneapi::Octree::Queries device_queries(data.queries->size(), &queue);
  device_queries.upload(data.queries->points);

  pcl::oneapi::Octree octree;
  octree.setQueue(queue);
  octree.setCloud(device_reference);
  octree.build();

  pcl::oneapi::NeighborIndices results;
  pcl::oneapi::Octree::ResultSqrDists distances;
  octree.nearestKSearchBatch(device_queries, data.k, results, distances);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    octree.nearestKSearchBatch(device_queries, data.k, results, distances);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(results.data.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<OctreeComparisonData> data;
  if (argc >= 3) {
    data = loadFileData(argv[1], argv[2], 1.0f, 6);
  }
  else {
    data = createSyntheticData(100000, 4096, 1.0f, 6);
  }

  // 1. Classical CPU Baselines
  benchmark::RegisterBenchmark("octree/classical_cpu/radius_search",
                               BM_ClassicalCPU_RadiusSearch,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark("octree/classical_cpu/approx_nearest",
                               BM_ClassicalCPU_ApproxNearestSearch,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark(
      "octree/classical_cpu/knn_search", BM_ClassicalCPU_KnnSearch, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "octree/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/radius_search",
                                 BM_OneAPI_DeviceResident_RadiusSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/approx_nearest",
                                 BM_OneAPI_DeviceResident_ApproxNearestSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/knn_search",
                                 BM_OneAPI_DeviceResident_KnnSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
