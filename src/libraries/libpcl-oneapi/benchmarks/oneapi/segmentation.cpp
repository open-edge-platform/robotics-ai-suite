#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/sample_consensus/method_types.h>
#include <pcl/sample_consensus/model_types.h>
#include <pcl/segmentation/sac_segmentation.h>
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

struct SegmentationComparisonData {
  PointCloud::Ptr cloud{new PointCloud};
  double distance_threshold{0.01};
  int max_iterations{50};
};

std::unique_ptr<SegmentationComparisonData>
createSyntheticPlanarData(std::size_t num_points)
{
  auto data = std::make_unique<SegmentationComparisonData>();
  data->cloud->width = static_cast<uint32_t>(num_points);
  data->cloud->height = 1;
  data->cloud->is_dense = true;
  data->cloud->points.resize(num_points);

  std::mt19937 gen(42);
  std::uniform_real_distribution<float> dist(-10.0f, 10.0f);
  std::normal_distribution<float> noise(0.0f, 0.005f);

  for (std::size_t i = 0; i < num_points; ++i) {
    data->cloud->points[i].x = dist(gen);
    data->cloud->points[i].y = dist(gen);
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

std::unique_ptr<SegmentationComparisonData>
loadFileData(const std::string& filename)
{
  auto data = std::make_unique<SegmentationComparisonData>();
  if (pcl::io::loadPCDFile(filename, *data->cloud) < 0)
    throw std::runtime_error("Failed to load segmentation benchmark PCD: " + filename);
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baseline (pcl::SACSegmentation)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_SacSegmentation(benchmark::State& state,
                                SegmentationComparisonData& data)
{
  pcl::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setOptimizeCoefficients(true);
  segmentation.setModelType(pcl::SACMODEL_PLANE);
  segmentation.setMethodType(pcl::SAC_RANSAC);
  segmentation.setMaxIterations(data.max_iterations);
  segmentation.setDistanceThreshold(data.distance_threshold);
  segmentation.setInputCloud(data.cloud);

  pcl::PointIndices inliers;
  pcl::ModelCoefficients coefficients;

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    segmentation.segment(inliers, coefficients);
    benchmark::DoNotOptimize(inliers.indices.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 2. oneAPI End-to-End (Host In / Host Out)
// ---------------------------------------------------------------------------

void
BM_OneAPI_EndToEndHost_SacSegmentation(benchmark::State& state,
                                       SegmentationComparisonData& data,
                                       sycl::queue& queue)
{
  pcl::oneapi::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setQueue(queue);
  segmentation.setOptimizeCoefficients(true);
  segmentation.setModelType(pcl::SACMODEL_PLANE);
  segmentation.setMethodType(pcl::SAC_RANSAC);
  segmentation.setMaxIterations(data.max_iterations);
  segmentation.setDistanceThreshold(data.distance_threshold);

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    auto device_cloud =
        pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);
    segmentation.setInputCloud(device_cloud);

    pcl::oneapi::PointIndicesDev inliers;
    pcl::ModelCoefficients coefficients;
    segmentation.segment(inliers, coefficients);
    queue.wait();
    benchmark::DoNotOptimize(coefficients.values.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

// ---------------------------------------------------------------------------
// 3. oneAPI Device-Resident (USM In / Device Compute)
// ---------------------------------------------------------------------------

void
BM_OneAPI_DeviceResident_SacSegmentation(benchmark::State& state,
                                         SegmentationComparisonData& data,
                                         sycl::queue& queue)
{
  state.PauseTiming();
  auto device_cloud =
      pcl::make_shared<pcl::oneapi::PointCloudDev<pcl::PointXYZ>>(data.cloud, &queue);

  pcl::oneapi::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setQueue(queue);
  segmentation.setOptimizeCoefficients(true);
  segmentation.setModelType(pcl::SACMODEL_PLANE);
  segmentation.setMethodType(pcl::SAC_RANSAC);
  segmentation.setMaxIterations(data.max_iterations);
  segmentation.setDistanceThreshold(data.distance_threshold);
  segmentation.setInputCloud(device_cloud);

  pcl::oneapi::PointIndicesDev inliers;
  pcl::ModelCoefficients coefficients;
  segmentation.segment(inliers, coefficients);
  queue.wait();
  state.ResumeTiming();

  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    segmentation.segment(inliers, coefficients);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(inliers.indices.ptr());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.cloud->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<SegmentationComparisonData> data;
  if (argc >= 2) {
    data = loadFileData(argv[1]);
  }
  else {
    data = createSyntheticPlanarData(50000);
  }

  // 1. Classical CPU Baseline
  benchmark::RegisterBenchmark("segmentation/classical_cpu/sac_plane",
                               BM_ClassicalCPU_SacSegmentation,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "segmentation/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/sac_plane",
                                 BM_OneAPI_EndToEndHost_SacSegmentation,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "device_resident/sac_plane",
                                 BM_OneAPI_DeviceResident_SacSegmentation,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
