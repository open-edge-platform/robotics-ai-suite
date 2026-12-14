#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/surface/mls.h>
#include <pcl/search/kdtree.h>
#include <pcl/surface/mls.h>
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
using OutputCloud = pcl::PointCloud<pcl::PointNormal>;

struct MlsComparisonData {
  PointCloud::Ptr input{new PointCloud};
  double search_radius{0.1};
  int polynomial_order{2};
};

std::unique_ptr<MlsComparisonData>
createSyntheticData(std::size_t num_points)
{
  auto data = std::make_unique<MlsComparisonData>();
  data->input =
      pcl::benchmarks::generateStandardPointCloud<pcl::PointXYZ>(num_points, 42, 5.0f);
  data->search_radius = 0.25;
  data->polynomial_order = 2;
  return data;
}

std::unique_ptr<MlsComparisonData>
loadFileData(const std::string& filename)
{
  auto data = std::make_unique<MlsComparisonData>();
  if (pcl::io::loadPCDFile(filename, *data->input) < 0)
    throw std::runtime_error("Failed to load surface benchmark PCD: " + filename);
  data->search_radius = 0.1;
  data->polynomial_order = 2;
  return data;
}

// ---------------------------------------------------------------------------
// 1. Classical CPU Baselines
// ---------------------------------------------------------------------------

void
BM_ClassicalCPU_MlsSimple(benchmark::State& state, MlsComparisonData& data)
{
  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls;
  mls.setComputeNormals(true);
  mls.setInputCloud(data.input);
  mls.setSearchMethod(pcl::make_shared<pcl::search::KdTree<pcl::PointXYZ>>());
  mls.setSearchRadius(data.search_radius);
  mls.setPolynomialOrder(data.polynomial_order);

  OutputCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    mls.process(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.input->size(), "points");
}

void
BM_ClassicalCPU_MlsOrthogonal(benchmark::State& state, MlsComparisonData& data)
{
  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls;
  mls.setComputeNormals(true);
  mls.setInputCloud(data.input);
  mls.setSearchMethod(pcl::make_shared<pcl::search::KdTree<pcl::PointXYZ>>());
  mls.setSearchRadius(data.search_radius);
  mls.setPolynomialOrder(data.polynomial_order);

  OutputCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    mls.process(output);
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.input->size(), "points");
}

// ---------------------------------------------------------------------------
// 2. oneAPI Multi-Device
// ---------------------------------------------------------------------------

void
BM_OneAPI_Mls(benchmark::State& state,
              MlsComparisonData& data,
              pcl::oneapi::MLSResult::ProjectionMethod projection_method,
              sycl::queue& queue)
{
  pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls;
  mls.setQueue(queue);
  mls.setComputeNormals(true);
  mls.setInputCloud(data.input);
  auto tree = pcl::make_shared<pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>>();
  tree->setQueue(queue);
  mls.setSearchMethod(tree);
  mls.setSearchBlockSize(20000);
  mls.setProjectionMethod(projection_method);
  mls.setPolynomialOrder(data.polynomial_order);
  mls.setSearchRadius(data.search_radius);

  OutputCloud output;
  pcl::benchmarks::HardwareMetrics hw;
  hw.start();

  for (auto _ : state) {
    mls.process(output);
    queue.wait();
    benchmark::DoNotOptimize(output.points.data());
  }

  hw.stop(state);
  pcl::benchmarks::setThroughputCounters(state, data.input->size(), "points");
}

} // namespace

int
main(int argc, char** argv)
{
  benchmark::Initialize(&argc, argv);

  std::unique_ptr<MlsComparisonData> data;
  if (argc >= 2) {
    data = loadFileData(argv[1]);
  }
  else {
    data = createSyntheticData(10000);
  }

  // 1. Classical CPU Baselines
  benchmark::RegisterBenchmark(
      "surface/classical_cpu/mls_simple", BM_ClassicalCPU_MlsSimple, std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  benchmark::RegisterBenchmark("surface/classical_cpu/mls_orthogonal",
                               BM_ClassicalCPU_MlsOrthogonal,
                               std::ref(*data))
      ->Unit(benchmark::kMillisecond);

  // 2. Discover available oneAPI devices
  static auto available_devices = pcl::benchmarks::getAvailableDevices();

  for (auto& dev : available_devices) {
    const std::string dev_prefix = "surface/" + dev.name + "/";

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/mls_simple",
                                 BM_OneAPI_Mls,
                                 std::ref(*data),
                                 pcl::oneapi::MLSResult::SIMPLE,
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);

    benchmark::RegisterBenchmark(dev_prefix + "end_to_end_host/mls_orthogonal",
                                 BM_OneAPI_Mls,
                                 std::ref(*data),
                                 pcl::oneapi::MLSResult::ORTHOGONAL,
                                 std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond);
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
