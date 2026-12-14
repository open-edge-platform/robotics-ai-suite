#include <pcl/io/pcd_io.h>
#include <pcl/kdtree/kdtree_flann.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/point_cloud.h>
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

struct KdTreeComparisonData {
  PointCloud::Ptr reference{new PointCloud};
  PointCloud::Ptr queries{new PointCloud};
  float radius{1.0f};
  int k{32};
};

std::unique_ptr<KdTreeComparisonData>
createSyntheticData(std::size_t num_reference,
                    std::size_t num_queries,
                    float radius,
                    int k)
{
  auto data = std::make_unique<KdTreeComparisonData>();
  data->reference = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_reference, 42, 50.0f);
  data->queries = pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(
      num_queries, 1337, 50.0f);
  data->radius = radius;
  data->k = k;
  return data;
}

std::unique_ptr<KdTreeComparisonData>
loadFileData(const std::string& ref_file,
             const std::string& query_file,
             float radius,
             int k)
{
  auto data = std::make_unique<KdTreeComparisonData>();
  if (pcl::io::loadPCDFile(ref_file, *data->reference) < 0 ||
      pcl::io::loadPCDFile(query_file, *data->queries) < 0) {
    throw std::runtime_error("Failed to load KdTree benchmark input PCD files");
  }
  data->radius = radius;
  data->k = k;
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baseline (Native FLANN Single Index)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_RadiusSearch(benchmark::State& state, KdTreeComparisonData& data)
{
  pcl::KdTreeFLANN<pcl::PointXYZ> tree;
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
BM_ClassicalCPU_KnnSearch(benchmark::State& state, KdTreeComparisonData& data)
{
  pcl::KdTreeFLANN<pcl::PointXYZ> tree;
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
                                    KdTreeComparisonData& data,
                                    sycl::queue& queue)
{
  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> tree;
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

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM / Device Memory In / Device Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_RadiusSearch(benchmark::State& state,
                                      KdTreeComparisonData& data,
                                      sycl::queue& queue)
{
  state.PauseTiming();
  auto device_ref = pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(
      data.reference, &queue);
  auto device_queries =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.queries, &queue);

  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  tree.setInputCloud(device_ref, data.radius);

  pcl::oneapi::DeviceArray<int> device_indices;
  pcl::oneapi::DeviceArray<float> device_distances;
  pcl::oneapi::DeviceArray<int> device_splits;

  // Warmup run
  tree.fixedRadiusSearch(
      device_queries, device_indices, device_distances, device_splits);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    tree.fixedRadiusSearch(
        device_queries, device_indices, device_distances, device_splits);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(device_splits.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.queries->size(), "queries");
}

void
BM_OneAPI_DeviceResident_KnnSearch(benchmark::State& state,
                                   KdTreeComparisonData& data,
                                   sycl::queue& queue)
{
  state.PauseTiming();
  auto device_ref = pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>();
  device_ref->points.create(data.reference->size(), pcl::oneapi::DEVICE_MEMORY, &queue);
  device_ref->width = data.reference->width;
  device_ref->height = data.reference->height;
  device_ref->is_dense = data.reference->is_dense;
  queue
      .memcpy(device_ref->points.ptr(),
              data.reference->points.data(),
              data.reference->size() * sizeof(pcl::PointXYZ))
      .wait_and_throw();

  auto device_queries = pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>();
  device_queries->points.create(
      data.queries->size(), pcl::oneapi::DEVICE_MEMORY, &queue);
  device_queries->width = data.queries->width;
  device_queries->height = data.queries->height;
  device_queries->is_dense = data.queries->is_dense;
  queue
      .memcpy(device_queries->points.ptr(),
              data.queries->points.data(),
              data.queries->size() * sizeof(pcl::PointXYZ))
      .wait_and_throw();

  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  tree.setInputCloud(device_ref);

  pcl::oneapi::DeviceArray<int> device_indices;
  pcl::oneapi::DeviceArray<float> device_distances;
  device_indices.create(
      data.queries->size() * data.k, pcl::oneapi::DEVICE_MEMORY, &queue);
  device_distances.create(
      data.queries->size() * data.k, pcl::oneapi::DEVICE_MEMORY, &queue);

  // Warmup
  tree.nearestKSearch(device_queries, data.k, device_indices, device_distances);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    tree.nearestKSearch(device_queries, data.k, device_indices, device_distances);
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

  std::unique_ptr<KdTreeComparisonData> data;

  if (argc >= 3) {
    data = loadFileData(argv[1], argv[2], 1.0f, 32);
  }
  else {
    // Standard synthetic representative dataset: 100k reference points, 4k query points
    data = createSyntheticData(100000, 4096, 2.5f, 32);
  }

  // 1. Register Classical CPU benchmarks
  benchmark::RegisterBenchmark("kdtree/classical_cpu/radius_search",
                               BM_ClassicalCPU_RadiusSearch,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark(
      "kdtree/classical_cpu/knn_search", BM_ClassicalCPU_KnnSearch, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices (CPU, GPU0, GPU1...) and register for each
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "kdtree/" + dev.name + "/";

    // End-to-end host benchmark
    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/radius_search",
                                 BM_OneAPI_EndToEndHost_RadiusSearch,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    // Device-resident benchmarks
    benchmark::RegisterBenchmark(dev_prefix + "device_resident/radius_search",
                                 BM_OneAPI_DeviceResident_RadiusSearch,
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