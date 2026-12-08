#include <pcl/filters/passthrough.h>
#include <pcl/filters/statistical_outlier_removal.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/oneapi/filters/statistical_outlier_removal.h>
#include <pcl/oneapi/filters/voxel_grid.h>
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

struct FiltersComparisonData {
  PointCloud::Ptr cloud{new PointCloud};
};

std::unique_ptr<FiltersComparisonData>
createSyntheticData(std::size_t num_points)
{
  auto data = std::make_unique<FiltersComparisonData>();
  data->cloud =
      pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(num_points, 42, 10.0f);
  return data;
}

std::unique_ptr<FiltersComparisonData>
loadFileData(const std::string& filename)
{
  auto data = std::make_unique<FiltersComparisonData>();
  if (pcl::io::loadPCDFile(filename, *data->cloud) < 0)
    throw std::runtime_error("Failed to load filter benchmark input PCD file: " +
                             filename);
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baselines
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_PassThrough(benchmark::State& state, FiltersComparisonData& data)
{
  pcl::PassThrough<pcl::PointXYZ> filter;
  filter.setInputCloud(data.cloud);
  filter.setFilterFieldName("z");
  filter.setFilterLimits(0.f, 2.5f);

  PointCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    filter.filter(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

void
BM_ClassicalCPU_VoxelGrid(benchmark::State& state, FiltersComparisonData& data)
{
  pcl::VoxelGrid<pcl::PointXYZ> filter;
  filter.setInputCloud(data.cloud);
  filter.setLeafSize(0.1f, 0.1f, 0.1f);

  PointCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    filter.filter(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

void
BM_ClassicalCPU_StatisticalOutlierRemoval(benchmark::State& state,
                                          FiltersComparisonData& data)
{
  pcl::StatisticalOutlierRemoval<pcl::PointXYZ> filter;
  filter.setInputCloud(data.cloud);
  filter.setMeanK(50);
  filter.setStddevMulThresh(1.0);

  PointCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    filter.filter(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 2. oneAPI End-to-End (Host In / Host Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_EndToEndHost_PassThrough(benchmark::State& state,
                                   FiltersComparisonData& data,
                                   sycl::queue& queue)
{
  pcl::oneapi::PassThrough<pcl::PointXYZ> filter;
  filter.setQueue(queue);
  filter.setInputCloud(data.cloud);
  filter.setFilterFieldName("z");
  filter.setFilterLimits(0.f, 2.5f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output;
  PointCloud host_output;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    filter.filter(output);
    output.download(host_output);
    benchmark::DoNotOptimize(host_output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

void
BM_OneAPI_EndToEndHost_VoxelGrid(benchmark::State& state,
                                 FiltersComparisonData& data,
                                 sycl::queue& queue)
{
  pcl::oneapi::VoxelGrid<pcl::PointXYZ> filter;
  filter.setQueue(queue);
  filter.setInputCloud(data.cloud);
  filter.setLeafSize(0.1f, 0.1f, 0.1f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output;
  PointCloud host_output;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    filter.filter(output);
    output.download(host_output);
    benchmark::DoNotOptimize(host_output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM / Device Memory In / Device Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_PassThrough(benchmark::State& state,
                                     FiltersComparisonData& data,
                                     sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);

  pcl::oneapi::PassThrough<pcl::PointXYZ> filter;
  filter.setQueue(queue);
  filter.setInputCloud(device_cloud);
  filter.setFilterFieldName("z");
  filter.setFilterLimits(0.f, 2.5f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output;
  filter.filter(output);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    filter.filter(output);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(output.points.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

void
BM_OneAPI_DeviceResident_VoxelGrid(benchmark::State& state,
                                   FiltersComparisonData& data,
                                   sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);

  pcl::oneapi::VoxelGrid<pcl::PointXYZ> filter;
  filter.setQueue(queue);
  filter.setInputCloud(device_cloud);
  filter.setLeafSize(0.1f, 0.1f, 0.1f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output;
  filter.filter(output);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    filter.filter(output);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(output.points.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

void
BM_OneAPI_DeviceResident_StatisticalOutlierRemoval(benchmark::State& state,
                                                   FiltersComparisonData& data,
                                                   sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);

  pcl::oneapi::StatisticalOutlierRemoval<pcl::PointXYZ> filter;
  filter.setQueue(queue);
  filter.setInputCloud(device_cloud);
  filter.setMeanK(50);
  filter.setStddevMulThresh(1.0);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output;
  filter.filter(output);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    filter.filter(output);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(output.points.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<FiltersComparisonData> data;
  if (argc >= 2) {
    data = loadFileData(argv[1]);
  }
  else {
    data = createSyntheticData(100000);
  }

  // 1. Classical CPU Baselines
  benchmark::RegisterBenchmark(
      "filters/classical_cpu/passthrough", BM_ClassicalCPU_PassThrough, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark(
      "filters/classical_cpu/voxel_grid", BM_ClassicalCPU_VoxelGrid, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark("filters/classical_cpu/statistical_outlier_removal",
                               BM_ClassicalCPU_StatisticalOutlierRemoval,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "filters/" + dev.name + "/";

    // PassThrough
    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/passthrough",
                                 BM_OneAPI_EndToEndHost_PassThrough,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/passthrough",
                                 BM_OneAPI_DeviceResident_PassThrough,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();

    // VoxelGrid
    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/voxel_grid",
                                 BM_OneAPI_EndToEndHost_VoxelGrid,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/voxel_grid",
                                 BM_OneAPI_DeviceResident_VoxelGrid,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();

    // StatisticalOutlierRemoval
    benchmark::RegisterBenchmark(dev_prefix +
                                     "device_resident/statistical_outlier_removal",
                                 BM_OneAPI_DeviceResident_StatisticalOutlierRemoval,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}