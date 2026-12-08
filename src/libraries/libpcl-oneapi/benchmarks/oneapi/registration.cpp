#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/registration/ia_ransac.h>
#include <pcl/oneapi/registration/icp.h>
#include <pcl/registration/icp.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include "../common/benchmark_harness.h"
#include <benchmark/benchmark.h>

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

struct IcpComparisonData {
  PointCloud::Ptr source{new PointCloud};
  PointCloud::Ptr target{new PointCloud};
};

std::unique_ptr<IcpComparisonData>
createSyntheticData(std::size_t num_points)
{
  auto data = std::make_unique<IcpComparisonData>();
  data->source =
      pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(num_points, 42, 10.0f);
  data->target->width = data->source->width;
  data->target->height = data->source->height;
  data->target->is_dense = true;
  data->target->points.resize(num_points);

  for (std::size_t i = 0; i < num_points; ++i) {
    data->target->points[i].x = data->source->points[i].x + 0.1f;
    data->target->points[i].y = data->source->points[i].y + 0.05f;
    data->target->points[i].z = data->source->points[i].z + 0.02f;
  }
  return data;
}

std::unique_ptr<IcpComparisonData>
loadFileData(const std::string& src_file, const std::string& tgt_file)
{
  auto data = std::make_unique<IcpComparisonData>();
  if (pcl::io::loadPCDFile(src_file, *data->source) < 0 ||
      pcl::io::loadPCDFile(tgt_file, *data->target) < 0)
    throw std::runtime_error("Failed to load registration benchmark PCD files");
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baseline (pcl::IterativeClosestPoint)
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_ICP(benchmark::State& state, IcpComparisonData& data)
{
  pcl::IterativeClosestPoint<pcl::PointXYZ, pcl::PointXYZ> registration;
  registration.setMaximumIterations(20);
  registration.setTransformationEpsilon(1e-12);
  registration.setMaxCorrespondenceDistance(2.f);
  registration.setInputSource(data.source);
  registration.setInputTarget(data.target);

  PointCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    registration.align(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.source->size(), "points");
}

// ---------------------------------------------------------------------------
// 2. oneAPI Multi-Device
// ---------------------------------------------------------------------------

void
BM_OneAPI_ICP(benchmark::State& state, IcpComparisonData& data, sycl::queue& queue)
{
  pcl::oneapi::IterativeClosestPoint<pcl::PointXYZ, pcl::PointXYZ> registration;
  registration.setQueue(queue);
  registration.setMaximumIterations(20);
  registration.setTransformationEpsilon(1e-12);
  registration.setMaxCorrespondenceDistance(2.f);
  registration.setInputSource(data.source);
  registration.setInputTarget(data.target);

  PointCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    const auto start = std::chrono::steady_clock::now();
    registration.align(output);
    queue.wait();
    const auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.source->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<IcpComparisonData> data;
  if (argc >= 3) {
    data = loadFileData(argv[1], argv[2]);
  }
  else {
    data = createSyntheticData(10000);
  }

  // 1. Classical CPU Baseline
  benchmark::RegisterBenchmark(
      "registration/classical_cpu/icp", BM_ClassicalCPU_ICP, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "registration/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/icp",
                                 BM_OneAPI_ICP,
                                 std::ref(*data),
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
