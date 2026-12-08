#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/oneapi/sample_consensus/ransac.h>
#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/sample_consensus/ransac.h>
#include <pcl/sample_consensus/sac_model_plane.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../common/benchmark_harness.h"
#include <benchmark/benchmark.h>

#include <chrono>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

struct SacComparisonData {
  PointCloud::Ptr cloud{new PointCloud};
  double distance_threshold{0.03};
  int max_iterations{1000};
};

std::unique_ptr<SacComparisonData>
createSyntheticPlanarData(std::size_t num_points)
{
  auto data = std::make_unique<SacComparisonData>();
  data->cloud->width = static_cast<uint32_t>(num_points);
  data->cloud->height = 1;
  data->cloud->is_dense = true;
  data->cloud->points.resize(num_points);

  std::mt19937 gen(42);
  std::uniform_real_distribution<float> dist(-10.0f, 10.0f);
  std::normal_distribution<float> noise(0.0f, 0.01f);

  for (std::size_t i = 0; i < num_points; ++i) {
    data->cloud->points[i].x = dist(gen);
    data->cloud->points[i].y = dist(gen);
    // 80% inliers on plane z = 0.5x - 0.2y + 1.0, 20% outliers
    if (i < num_points * 8 / 10) {
      data->cloud->points[i].z = 0.5f * data->cloud->points[i].x -
                                 0.2f * data->cloud->points[i].y + 1.0f + noise(gen);
    }
    else {
      data->cloud->points[i].z = dist(gen);
    }
  }
  return data;
}

std::unique_ptr<SacComparisonData>
loadFileData(const std::string& filename)
{
  auto data = std::make_unique<SacComparisonData>();
  if (pcl::io::loadPCDFile(filename, *data->cloud) < 0)
    throw std::runtime_error("Failed to load sample consensus benchmark PCD: " +
                             filename);
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baseline (pcl::RandomSampleConsensus)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_PlaneRansac(benchmark::State& state, SacComparisonData& data)
{
  auto model =
      pcl::make_shared<pcl::SampleConsensusModelPlane<pcl::PointXYZ>>(data.cloud);
  pcl::RandomSampleConsensus<pcl::PointXYZ> ransac(model, data.distance_threshold);
  ransac.setMaxIterations(data.max_iterations);

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    ransac.computeModel();
    benchmark::DoNotOptimize(ransac);
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 2. oneAPI End-to-End (Host In / Host Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_EndToEndHost_PlaneRansac(benchmark::State& state,
                                   SacComparisonData& data,
                                   sycl::queue& queue)
{
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    auto device_cloud =
        pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);
    auto model =
        pcl::make_shared<pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ>>(
            device_cloud);
    pcl::oneapi::RandomSampleConsensus<pcl::PointXYZ> ransac(model,
                                                             data.distance_threshold);
    ransac.setMaxIterations(data.max_iterations);
    ransac.computeModel();
    queue.wait();
    benchmark::DoNotOptimize(ransac);
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM In / Device Compute)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_PlaneRansac(benchmark::State& state,
                                     SacComparisonData& data,
                                     sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);
  auto model = pcl::make_shared<pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ>>(
      device_cloud);
  model->setQueue(queue);
  pcl::oneapi::RandomSampleConsensus<pcl::PointXYZ> ransac(model,
                                                           data.distance_threshold);
  ransac.setMaxIterations(data.max_iterations);

  ransac.computeModel();
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    ransac.computeModel();
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(ransac);
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<SacComparisonData> data;
  if (argc >= 2) {
    data = loadFileData(argv[1]);
  }
  else {
    data = createSyntheticPlanarData(50000);
  }

  // 1. Classical CPU Baseline
  benchmark::RegisterBenchmark("sample_consensus/classical_cpu/plane_ransac",
                               BM_ClassicalCPU_PlaneRansac,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "sample_consensus/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/plane_ransac",
                                 BM_OneAPI_EndToEndHost_PlaneRansac,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/plane_ransac",
                                 BM_OneAPI_DeviceResident_PlaneRansac,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
