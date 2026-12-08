#include <pcl/common/common.h>
#include <pcl/features/normal_3d.h>
#ifdef _OPENMP
#include <pcl/features/normal_3d_omp.h>
#endif
#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/features/normal_3d.h>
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
using NormalsCloud = pcl::PointCloud<pcl::Normal>;
using DeviceCloud = pcl::oneapi::PointCloudDev<pcl::PointXYZ>;
using DeviceNormals = pcl::oneapi::PointCloudDev<pcl::Normal>;

struct FeaturesComparisonData {
  PointCloud::Ptr cloud{new PointCloud};
  int k{32};
};

std::unique_ptr<FeaturesComparisonData>
createSyntheticData(std::size_t num_points, int k = 32)
{
  auto data = std::make_unique<FeaturesComparisonData>();
  data->cloud =
      pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(num_points, 42, 10.0f);
  data->k = k;
  return data;
}

std::unique_ptr<FeaturesComparisonData>
loadFileData(const std::string& filename, int k = 32)
{
  auto data = std::make_unique<FeaturesComparisonData>();
  if (pcl::io::loadPCDFile(filename, *data->cloud) < 0)
    throw std::runtime_error("Failed to load features benchmark input PCD: " +
                             filename);
  data->k = k;
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baselines
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_NormalEstimation(benchmark::State& state, FeaturesComparisonData& data)
{
  pcl::NormalEstimation<pcl::PointXYZ, pcl::Normal> estimator;
  estimator.setInputCloud(data.cloud);
  estimator.setKSearch(data.k);

  NormalsCloud normals;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    estimator.compute(normals);
    benchmark::DoNotOptimize(normals.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

#ifdef _OPENMP
void
BM_ClassicalOpenMP_NormalEstimation(benchmark::State& state,
                                    FeaturesComparisonData& data)
{
  pcl::NormalEstimationOMP<pcl::PointXYZ, pcl::Normal> estimator;
  estimator.setInputCloud(data.cloud);
  estimator.setKSearch(data.k);

  NormalsCloud normals;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    estimator.compute(normals);
    benchmark::DoNotOptimize(normals.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}
#endif

// ---------------------------------------------------------------------------
// 2. oneAPI End-to-End (Host In / Host Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_EndToEndHost_NormalEstimation(benchmark::State& state,
                                        FeaturesComparisonData& data,
                                        sycl::queue& queue)
{
  pcl::oneapi::NormalEstimation<pcl::PointXYZ, pcl::Normal> estimator;
  estimator.setQueue(queue);

  auto search_tree = pcl::make_shared<pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>>();
  search_tree->setQueue(queue);
  estimator.setSearchMethod(search_tree);
  estimator.setKSearch(data.k);

  NormalsCloud host_normals;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    auto device_cloud = pcl::make_shared<DeviceCloud>(data.cloud, &queue);
    estimator.setInputCloud(device_cloud);
    DeviceNormals device_normals;
    estimator.compute(device_normals);
    queue.wait();
    device_normals.download(host_normals);
    benchmark::DoNotOptimize(host_normals.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM In / Device Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_NormalEstimation(benchmark::State& state,
                                          FeaturesComparisonData& data,
                                          sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud = pcl::make_shared<DeviceCloud>(data.cloud, &queue);

  pcl::oneapi::NormalEstimation<pcl::PointXYZ, pcl::Normal> estimator;
  estimator.setQueue(queue);
  estimator.setInputCloud(device_cloud);

  auto search_tree = pcl::make_shared<pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>>();
  search_tree->setQueue(queue);
  estimator.setSearchMethod(search_tree);
  estimator.setKSearch(data.k);

  DeviceNormals device_normals;
  estimator.compute(device_normals);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    estimator.compute(device_normals);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(device_normals.points.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<FeaturesComparisonData> data;
  if (argc >= 2) {
    data = loadFileData(argv[1], 32);
  }
  else {
    data = createSyntheticData(50000, 32);
  }

  // 1. Classical CPU Baselines
  benchmark::RegisterBenchmark("features/classical_cpu/normal_estimation",
                               BM_ClassicalCPU_NormalEstimation,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

#ifdef _OPENMP
  benchmark::RegisterBenchmark("features/classical_openmp/normal_estimation",
                               BM_ClassicalOpenMP_NormalEstimation,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);
#endif

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "features/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/normal_estimation",
                                 BM_OneAPI_EndToEndHost_NormalEstimation,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/normal_estimation",
                                 BM_OneAPI_DeviceResident_NormalEstimation,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
