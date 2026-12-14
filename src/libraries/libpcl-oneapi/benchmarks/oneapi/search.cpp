#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/search/kdtree.h>
#include <pcl/search/kdtree.h>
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

struct SearchComparisonData {
  PointCloud::Ptr reference{new PointCloud};
  PointCloud::Ptr queries{new PointCloud};
  double radius{0.25};
  int k{32};
};

std::unique_ptr<SearchComparisonData>
createSyntheticData(std::size_t num_reference,
                    std::size_t num_queries,
                    double radius,
                    int k)
{
  auto data = std::make_unique<SearchComparisonData>();
  data->reference = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_reference, 42, 50.0f);
  data->queries = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_queries, 1337, 50.0f);
  data->radius = radius;
  data->k = k;
  return data;
}

std::unique_ptr<SearchComparisonData>
loadFileData(const std::string& ref_file,
             const std::string& query_file,
             double radius,
             int k)
{
  auto data = std::make_unique<SearchComparisonData>();
  if (pcl::io::loadPCDFile(ref_file, *data->reference) < 0 ||
      pcl::io::loadPCDFile(query_file, *data->queries) < 0) {
    throw std::runtime_error("Failed to load search benchmark input PCD files");
  }
  data->radius = radius;
  data->k = k;
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baseline (pcl::search::KdTree)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_RadiusSearch(benchmark::State& state, SearchComparisonData& data)
{
  pcl::search::KdTree<pcl::PointXYZ> tree;
  tree.setInputCloud(data.reference);

  std::vector<std::vector<int>> indices(data.queries->size());
  std::vector<std::vector<float>> distances(data.queries->size());

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    for (std::size_t i = 0; i < data.queries->size(); ++i) {
      tree.radiusSearch((*data.queries)[i], data.radius, indices[i], distances[i]);
    }
    benchmark::DoNotOptimize(indices.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_ClassicalCPU_KnnSearch(benchmark::State& state, SearchComparisonData& data)
{
  pcl::search::KdTree<pcl::PointXYZ> tree;
  tree.setInputCloud(data.reference);

  std::vector<std::vector<int>> indices(data.queries->size(), std::vector<int>(data.k));
  std::vector<std::vector<float>> distances(data.queries->size(),
                                            std::vector<float>(data.k));

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    for (std::size_t i = 0; i < data.queries->size(); ++i) {
      tree.nearestKSearch((*data.queries)[i], data.k, indices[i], distances[i]);
    }
    benchmark::DoNotOptimize(indices.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

// ---------------------------------------------------------------------------
// 2. oneAPI End-to-End (Host In / Host Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_EndToEndHost_RadiusSearch(benchmark::State& state,
                                    SearchComparisonData& data,
                                    sycl::queue& queue)
{
  pcl::oneapi::search::KdTree<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  tree.setInputCloud(data.reference);

  std::vector<std::vector<int>> indices;
  std::vector<std::vector<float>> distances;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    tree.radiusSearch(data.queries, data.radius, indices, distances);
    benchmark::DoNotOptimize(indices.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_OneAPI_EndToEndHost_KnnSearch(benchmark::State& state,
                                 SearchComparisonData& data,
                                 sycl::queue& queue)
{
  pcl::oneapi::search::KdTree<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  tree.setInputCloud(data.reference);

  std::vector<std::vector<int>> indices;
  std::vector<std::vector<float>> distances;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    tree.nearestKSearch(data.queries, data.k, indices, distances);
    benchmark::DoNotOptimize(indices.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM / Device Memory In / Device Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_KnnSearch(benchmark::State& state,
                                   SearchComparisonData& data,
                                   sycl::queue& queue)
{
  state.PauseTiming();
  pcl::oneapi::search::KdTree<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  tree.setInputCloud(data.reference);

  pcl::oneapi::DeviceArray<int> device_indices;
  pcl::oneapi::DeviceArray<float> device_distances;
  pcl::oneapi::DeviceArray<int> device_splits;

  // Warmup run
  tree.nearestKSearch(
      data.queries, data.k, device_indices, device_distances, device_splits);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    tree.nearestKSearch(
        data.queries, data.k, device_indices, device_distances, device_splits);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(device_indices.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<SearchComparisonData> data;

  if (argc >= 3) {
    data = loadFileData(argv[1], argv[2], 0.25, 32);
  }
  else {
    data = createSyntheticData(100000, 4096, 2.5, 32);
  }

  // 1. Classical CPU Baseline
  benchmark::RegisterBenchmark("search/classical_cpu/radius_search",
                               BM_ClassicalCPU_RadiusSearch,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark(
      "search/classical_cpu/knn_search", BM_ClassicalCPU_KnnSearch, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "search/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/radius_search",
                                 BM_OneAPI_EndToEndHost_RadiusSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/knn_search",
                                 BM_OneAPI_EndToEndHost_KnnSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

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
