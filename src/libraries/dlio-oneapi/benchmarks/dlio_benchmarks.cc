/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Google Benchmark Suite for DLIO Stages & Full Pipeline  *
 *                                                         *
 ***********************************************************/

#include "dlio/benchmark_harness.h"
#include "dlio/odom_cpu.h"
#include "dlio/oneapi/odom_oneapi.h"
#include "nano_gicp/nano_gicp.h"
#include "nano_gicp/oneapi/nano_gicp_oneapi.h"

#include <benchmark/benchmark.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/oneapi/filters/voxel_grid.h>

namespace
{

struct StageBenchmarkData
{
  pcl::PointCloud<PointType>::Ptr raw_scan;
  pcl::PointCloud<PointType>::Ptr source_scan;
  pcl::PointCloud<PointType>::Ptr target_submap;
  pcl::PointCloud<pcl::PointXYZ>::Ptr raw_xyz;
  Eigen::Matrix4f initial_guess{Eigen::Matrix4f::Identity()};
};

std::unique_ptr<StageBenchmarkData> createStageData(std::size_t raw_pts = 24000)
{
  auto data = std::make_unique<StageBenchmarkData>();
  data->target_submap = dlio::benchmarks::generateStructuredWorldMap(raw_pts, 42);

  // Create a slightly perturbed scan from the world map
  Eigen::Affine3f delta = Eigen::Affine3f::Identity();
  delta.translation() << 0.12f, -0.08f, 0.03f;
  delta.rotate(Eigen::AngleAxisf(0.03f, Eigen::Vector3f::UnitZ()));

  data->raw_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
  pcl::transformPointCloud(*data->target_submap, *data->raw_scan, delta.matrix().inverse());

  data->raw_xyz = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  data->raw_xyz->width = data->raw_scan->width;
  data->raw_xyz->height = 1;
  data->raw_xyz->is_dense = true;
  data->raw_xyz->points.resize(data->raw_scan->size());
  for (std::size_t i = 0; i < data->raw_scan->size(); ++i) {
    data->raw_xyz->points[i].x = (*data->raw_scan)[i].x;
    data->raw_xyz->points[i].y = (*data->raw_scan)[i].y;
    data->raw_xyz->points[i].z = (*data->raw_scan)[i].z;
  }

  pcl::VoxelGrid<PointType> vg;
  vg.setLeafSize(0.25f, 0.25f, 0.25f);
  vg.setInputCloud(data->raw_scan);
  data->source_scan = pcl::make_shared<pcl::PointCloud<PointType>>();
  vg.filter(*data->source_scan);

  return data;
}

// ---------------------------------------------------------------------------
// 1. VoxelGrid Preprocessing Stage
// ---------------------------------------------------------------------------

void BM_CPU_VoxelGrid(benchmark::State & state, StageBenchmarkData & data)
{
  pcl::VoxelGrid<PointType> voxel;
  voxel.setLeafSize(0.25f, 0.25f, 0.25f);
  voxel.setInputCloud(data.raw_scan);
  pcl::PointCloud<PointType> out;

  for (auto _ : state) {
    voxel.filter(out);
    benchmark::DoNotOptimize(out.points.data());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.raw_scan->size()));
}

void BM_OneAPI_VoxelGrid(benchmark::State & state, StageBenchmarkData & data, sycl::queue & q)
{
  pcl::oneapi::PointCloudDev<pcl::PointXYZ> dev_in(data.raw_xyz, &q);
  pcl::oneapi::PointCloudDev<pcl::PointXYZ> dev_out;
  pcl::oneapi::VoxelGrid<pcl::PointXYZ> voxel;
  voxel.setQueue(q);
  voxel.setLeafSize(0.25f, 0.25f, 0.25f);
  voxel.setInputCloud(dev_in.makeShared());

  // Warmup
  voxel.filter(dev_out);
  q.wait();

  for (auto _ : state) {
    auto start = std::chrono::steady_clock::now();
    voxel.filter(dev_out);
    q.wait();
    auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(dev_out.points.ptr());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.raw_xyz->size()));
}

// ---------------------------------------------------------------------------
// 2. Source Covariance Estimation Stage (KD-Tree + 20-NN + SVD/Eigen)
// ---------------------------------------------------------------------------

void BM_CPU_SourceCovariances(benchmark::State & state, StageBenchmarkData & data, int num_threads)
{
  nano_gicp::NanoGICP<PointType, PointType> gicp;
  gicp.setNumThreads(num_threads);
  gicp.setCorrespondenceRandomness(20);
  gicp.setInputSource(data.source_scan);

  for (auto _ : state) {
    gicp.calculateSourceCovariances();
    benchmark::DoNotOptimize(gicp.getSourceCovariances().get());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.source_scan->size()));
}

void BM_OneAPI_SourceCovariances(
  benchmark::State & state, StageBenchmarkData & data, sycl::queue & q)
{
  nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp;
  gicp.setQueue(q);
  gicp.setCorrespondenceRandomness(20);
  gicp.setInputSource(data.source_scan);

  // Warmup
  gicp.calculateSourceCovariances();
  q.wait();

  for (auto _ : state) {
    auto start = std::chrono::steady_clock::now();
    gicp.calculateSourceCovariances();
    q.wait();
    auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(gicp.getSourceCovariances().get());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.source_scan->size()));
}

void BM_CPU_ScaledCovariances(benchmark::State & state, std::size_t num_pts, int num_threads)
{
  auto dense_cloud = dlio::benchmarks::generateStructuredWorldMap(num_pts, 99);
  nano_gicp::NanoGICP<PointType, PointType> gicp;
  gicp.setNumThreads(num_threads);
  gicp.setCorrespondenceRandomness(20);
  gicp.setInputSource(dense_cloud);

  for (auto _ : state) {
    gicp.calculateSourceCovariances();
    benchmark::DoNotOptimize(gicp.getSourceCovariances().get());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(dense_cloud->size()));
}

void BM_OneAPI_ScaledCovariances(benchmark::State & state, std::size_t num_pts, sycl::queue & q)
{
  auto dense_cloud = dlio::benchmarks::generateStructuredWorldMap(num_pts, 99);
  nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp;
  gicp.setQueue(q);
  gicp.setCorrespondenceRandomness(20);
  gicp.setInputSource(dense_cloud);

  // Warmup
  gicp.calculateSourceCovariances();
  q.wait();

  for (auto _ : state) {
    auto start = std::chrono::steady_clock::now();
    gicp.calculateSourceCovariances();
    q.wait();
    auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(gicp.getSourceCovariances().get());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(dense_cloud->size()));
}

void BM_CPU_ScaledVoxelGrid(benchmark::State & state, std::size_t num_pts)
{
  auto cloud = dlio::benchmarks::generateStructuredWorldMap(num_pts, 77);
  auto xyz_in = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  xyz_in->width = cloud->width;
  xyz_in->height = 1;
  xyz_in->is_dense = true;
  xyz_in->points.resize(cloud->size());
  for (std::size_t i = 0; i < cloud->size(); ++i) {
    xyz_in->points[i].x = (*cloud)[i].x;
    xyz_in->points[i].y = (*cloud)[i].y;
    xyz_in->points[i].z = (*cloud)[i].z;
  }

  pcl::VoxelGrid<pcl::PointXYZ> voxel;
  voxel.setLeafSize(0.25f, 0.25f, 0.25f);
  voxel.setInputCloud(xyz_in);
  pcl::PointCloud<pcl::PointXYZ> out;

  for (auto _ : state) {
    voxel.filter(out);
    benchmark::DoNotOptimize(out.points.data());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(xyz_in->size()));
}

void BM_OneAPI_ScaledVoxelGrid(benchmark::State & state, std::size_t num_pts, sycl::queue & q)
{
  auto cloud = dlio::benchmarks::generateStructuredWorldMap(num_pts, 77);
  auto xyz_in = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  xyz_in->width = cloud->width;
  xyz_in->height = 1;
  xyz_in->is_dense = true;
  xyz_in->points.resize(cloud->size());
  for (std::size_t i = 0; i < cloud->size(); ++i) {
    xyz_in->points[i].x = (*cloud)[i].x;
    xyz_in->points[i].y = (*cloud)[i].y;
    xyz_in->points[i].z = (*cloud)[i].z;
  }

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> dev_in(xyz_in, &q);
  pcl::oneapi::PointCloudDev<pcl::PointXYZ> dev_out;
  pcl::oneapi::VoxelGrid<pcl::PointXYZ> voxel;
  voxel.setQueue(q);
  voxel.setLeafSize(0.25f, 0.25f, 0.25f);
  voxel.setInputCloud(dev_in.makeShared());

  voxel.filter(dev_out);
  q.wait();

  for (auto _ : state) {
    auto start = std::chrono::steady_clock::now();
    voxel.filter(dev_out);
    q.wait();
    auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(dev_out.points.ptr());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(xyz_in->size()));
}

// ---------------------------------------------------------------------------
// 3. Scan-to-Submap NanoGICP Alignment Stage
// ---------------------------------------------------------------------------

void BM_CPU_NanoGICP_Align(benchmark::State & state, StageBenchmarkData & data, int num_threads)
{
  nano_gicp::NanoGICP<PointType, PointType> gicp;
  gicp.setNumThreads(num_threads);
  gicp.setCorrespondenceRandomness(20);
  gicp.setMaximumIterations(20);
  gicp.setMaxCorrespondenceDistance(2.0);
  gicp.setInputSource(data.source_scan);
  gicp.calculateSourceCovariances();
  gicp.setInputTarget(data.target_submap);
  gicp.calculateTargetCovariances();

  pcl::PointCloud<PointType> aligned;
  for (auto _ : state) {
    gicp.align(aligned, data.initial_guess);
    benchmark::DoNotOptimize(aligned.points.data());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.source_scan->size()));
}

void BM_OneAPI_NanoGICP_Align(benchmark::State & state, StageBenchmarkData & data, sycl::queue & q)
{
  nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp;
  gicp.setQueue(q);
  gicp.setCorrespondenceRandomness(20);
  gicp.setMaximumIterations(20);
  gicp.setMaxCorrespondenceDistance(2.0);
  gicp.setInputSource(data.source_scan);
  gicp.calculateSourceCovariances();
  gicp.setInputTarget(data.target_submap);
  gicp.calculateTargetCovariances();

  pcl::PointCloud<PointType> aligned;
  // Warmup
  gicp.align(aligned, data.initial_guess);
  q.wait();

  for (auto _ : state) {
    auto start = std::chrono::steady_clock::now();
    gicp.align(aligned, data.initial_guess);
    q.wait();
    auto end = std::chrono::steady_clock::now();
    state.SetIterationTime(std::chrono::duration<double>(end - start).count());
    benchmark::DoNotOptimize(aligned.points.data());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(data.source_scan->size()));
}

}  // namespace

int main(int argc, char ** argv)
{
  int max_threads = 0;
  bool pin_cores = false;
  std::vector<char *> filtered_argv;
  filtered_argv.push_back(argv[0]);
  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if ((arg == "--max-threads" || arg == "--threads" || arg == "--cpu-threads") && i + 1 < argc) {
      max_threads = std::stoi(argv[++i]);
    } else if (arg == "--pin-cores") {
      pin_cores = true;
    } else {
      filtered_argv.push_back(argv[i]);
    }
  }
  int filtered_argc = static_cast<int>(filtered_argv.size());
  benchmark::Initialize(&filtered_argc, filtered_argv.data());

  dlio::benchmarks::ThreadBudgetGuard thread_guard(max_threads, pin_cores);

  static auto stage_data = createStageData(24000);
  static auto devices = dlio::benchmarks::getAvailableDevices();

  std::vector<int> cpu_threads;
  if (max_threads <= 0) {
    const int hw_threads = dlio::benchmarks::detectHardwareThreads();
    for (int nt : {1, 2, 3, 8}) {
      if (nt < hw_threads) {
        cpu_threads.push_back(nt);
      }
    }
    cpu_threads.push_back(hw_threads);
  } else if (max_threads == 1) {
    cpu_threads = {1};
  } else {
    cpu_threads = {1, max_threads};
  }

  // 1. VoxelGrid
  benchmark::RegisterBenchmark("dlio/voxel_grid/cpu", BM_CPU_VoxelGrid, std::ref(*stage_data))
    ->Unit(benchmark::kMillisecond);

  for (auto & dev : devices) {
    benchmark::RegisterBenchmark(
      ("dlio/voxel_grid/" + dev.name).c_str(), BM_OneAPI_VoxelGrid, std::ref(*stage_data),
      std::ref(*dev.queue))
      ->Unit(benchmark::kMillisecond)
      ->UseManualTime();
  }

  // 2. Source Covariances (KDTree + 20-NN + Plane Regularization)
  for (int nt : cpu_threads) {
    benchmark::RegisterBenchmark(
      ("dlio/source_covariances/cpu_" + std::to_string(nt) + "t").c_str(), BM_CPU_SourceCovariances,
      std::ref(*stage_data), nt)
      ->Unit(benchmark::kMillisecond);
  }

  for (auto & dev : devices) {
    benchmark::RegisterBenchmark(
      ("dlio/source_covariances/" + dev.name).c_str(), BM_OneAPI_SourceCovariances,
      std::ref(*stage_data), std::ref(*dev.queue))
      ->Unit(benchmark::kMillisecond)
      ->UseManualTime();
  }

  // 2b. Sensor-Scale Sweep: Covariance Estimation (16k, 32k, 65k, 131k, 262k)
  const std::vector<std::size_t> sweep_sizes = {16384, 32768, 65536, 131072, 262144};
  for (std::size_t sz : sweep_sizes) {
    const std::string tag = std::to_string(sz / 1024) + "k";
    for (int nt : cpu_threads) {
      benchmark::RegisterBenchmark(
        ("dlio/cov_sweep_" + tag + "/cpu_" + std::to_string(nt) + "t").c_str(),
        BM_CPU_ScaledCovariances, sz, nt)
        ->Unit(benchmark::kMillisecond);
    }

    for (auto & dev : devices) {
      benchmark::RegisterBenchmark(
        ("dlio/cov_sweep_" + tag + "/" + dev.name).c_str(), BM_OneAPI_ScaledCovariances, sz,
        std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
    }
  }

  // 2c. Sensor-Scale Sweep: VoxelGrid (16k, 65k, 131k, 262k)
  for (std::size_t sz :
       {std::size_t(16384), std::size_t(65536), std::size_t(131072), std::size_t(262144)}) {
    const std::string tag = std::to_string(sz / 1024) + "k";
    benchmark::RegisterBenchmark(
      ("dlio/voxel_sweep_" + tag + "/cpu").c_str(), BM_CPU_ScaledVoxelGrid, sz)
      ->Unit(benchmark::kMillisecond);
    for (auto & dev : devices) {
      benchmark::RegisterBenchmark(
        ("dlio/voxel_sweep_" + tag + "/" + dev.name).c_str(), BM_OneAPI_ScaledVoxelGrid, sz,
        std::ref(*dev.queue))
        ->Unit(benchmark::kMillisecond)
        ->UseManualTime();
    }
  }

  // 3. Scan-to-Submap NanoGICP Alignment
  for (int nt : cpu_threads) {
    benchmark::RegisterBenchmark(
      ("dlio/nanogicp_align/cpu_" + std::to_string(nt) + "t").c_str(), BM_CPU_NanoGICP_Align,
      std::ref(*stage_data), nt)
      ->Unit(benchmark::kMillisecond);
  }

  for (auto & dev : devices) {
    benchmark::RegisterBenchmark(
      ("dlio/nanogicp_align/" + dev.name).c_str(), BM_OneAPI_NanoGICP_Align, std::ref(*stage_data),
      std::ref(*dev.queue))
      ->Unit(benchmark::kMillisecond)
      ->UseManualTime();
  }

  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
