#pragma once

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <benchmark/benchmark.h>
#include <sycl/sycl.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace pcl {
namespace benchmarks {

// ---------------------------------------------------------------------------
// 1. SYCL Device Discovery & Queue Abstraction
// ---------------------------------------------------------------------------

struct DeviceTarget {
  std::string name;        // e.g. "oneapi_cpu", "oneapi_gpu_0", "oneapi_gpu_1"
  std::string device_name; // Full hardware name e.g. "Intel(R) Arc(TM) B580 Graphics"
  bool is_gpu{false};
  bool is_cpu{false};
  sycl::device device;
  std::unique_ptr<sycl::queue> queue;
};

inline std::vector<DeviceTarget>
getAvailableDevices()
{
  std::vector<DeviceTarget> targets;
  const auto platforms = sycl::platform::get_platforms();

  size_t gpu_idx = 0;
  size_t cpu_idx = 0;

  for (const auto& platform : platforms) {
    const auto platform_name = platform.get_info<sycl::info::platform::name>();
    const auto backend = platform.get_backend();

    const auto devices = platform.get_devices();
    for (const auto& dev : devices) {
      // Prefer Level Zero for Intel GPU devices; skip duplicate OpenCL GPU entries
      if (dev.is_gpu()) {
        if (backend == sycl::backend::opencl) {
          continue; // Avoid duplicate / conflicting GPU runs on OpenCL NEO driver
        }
        DeviceTarget target;
        target.name =
            (gpu_idx == 0) ? "oneapi_gpu" : ("oneapi_gpu_" + std::to_string(gpu_idx));
        target.device_name = dev.get_info<sycl::info::device::name>();
        target.is_gpu = true;
        target.device = dev;
        target.queue = std::make_unique<sycl::queue>(
            dev, sycl::property_list{sycl::property::queue::enable_profiling{}});
        targets.push_back(std::move(target));
        gpu_idx++;
      }
      else if (dev.is_cpu() && cpu_idx == 0) {
        DeviceTarget target;
        target.name = "oneapi_cpu";
        target.device_name = dev.get_info<sycl::info::device::name>();
        target.is_cpu = true;
        target.device = dev;
        target.queue = std::make_unique<sycl::queue>(
            dev, sycl::property_list{sycl::property::queue::enable_profiling{}});
        targets.push_back(std::move(target));
        cpu_idx++;
      }
    }
  }
  return targets;
}

// ---------------------------------------------------------------------------
// 2. Hardware Telemetry & Environmental Sensors (Power, Thermal)
// ---------------------------------------------------------------------------

struct HardwareMetrics {
  double start_temp_c{0.0};
  double end_temp_c{0.0};
  uint64_t start_energy_uj{0};
  uint64_t end_energy_uj{0};
  std::chrono::steady_clock::time_point start_time;
  std::chrono::steady_clock::time_point end_time;

  void
  start()
  {
    start_time = std::chrono::steady_clock::now();
    start_temp_c = readPackageTemperature();
    start_energy_uj = readPackageEnergyUj();
  }

  void
  stop(benchmark::State& state)
  {
    end_time = std::chrono::steady_clock::now();
    end_temp_c = readPackageTemperature();
    end_energy_uj = readPackageEnergyUj();

    const double elapsed_s =
        std::chrono::duration<double>(end_time - start_time).count();
    if (elapsed_s > 0.0 && end_energy_uj > start_energy_uj) {
      const double energy_j =
          static_cast<double>(end_energy_uj - start_energy_uj) / 1e6;
      const double avg_power_w = energy_j / elapsed_s;
      state.counters["avg_power_w"] =
          benchmark::Counter(avg_power_w, benchmark::Counter::kDefaults);
      state.counters["total_energy_j"] =
          benchmark::Counter(energy_j, benchmark::Counter::kDefaults);
    }
    if (end_temp_c > 0.0) {
      state.counters["cpu_temp_c"] =
          benchmark::Counter(end_temp_c, benchmark::Counter::kDefaults);
    }
    double gpu_temp = readGpuTemperature();
    if (gpu_temp > 0.0) {
      state.counters["gpu_temp_c"] =
          benchmark::Counter(gpu_temp, benchmark::Counter::kDefaults);
    }
  }

private:
  static double
  readPackageTemperature()
  {
    // Try CPU coretemp first
    for (int i = 0; i < 15; ++i) {
      std::string name_path = "/sys/class/hwmon/hwmon" + std::to_string(i) + "/name";
      std::ifstream name_f(name_path);
      if (name_f.is_open()) {
        std::string name;
        name_f >> name;
        if (name == "coretemp") {
          std::string temp_path =
              "/sys/class/hwmon/hwmon" + std::to_string(i) + "/temp1_input";
          std::ifstream temp_f(temp_path);
          double val = 0.0;
          if (temp_f >> val && val > 0.0)
            return val / 1000.0;
        }
      }
    }
    return 0.0;
  }

  static double
  readGpuTemperature()
  {
    // Try Xe GPU package temp
    for (int i = 0; i < 15; ++i) {
      std::string name_path = "/sys/class/hwmon/hwmon" + std::to_string(i) + "/name";
      std::ifstream name_f(name_path);
      if (name_f.is_open()) {
        std::string name;
        name_f >> name;
        if (name == "xe") {
          std::string temp_path =
              "/sys/class/hwmon/hwmon" + std::to_string(i) + "/temp2_input";
          std::ifstream temp_f(temp_path);
          double val = 0.0;
          if (temp_f >> val && val > 0.0)
            return val / 1000.0;
        }
      }
    }
    return 0.0;
  }

  static uint64_t
  readPackageEnergyUj()
  {
    // Try Linux RAPL energy sensor
    std::ifstream f("/sys/class/powercap/intel-rapl/intel-rapl:0/energy_uj");
    if (f.is_open()) {
      uint64_t uj = 0;
      if (f >> uj) {
        return uj;
      }
    }
    return 0;
  }
};

// ---------------------------------------------------------------------------
// 3. Standardized Synthetic Dataset Generator
// ---------------------------------------------------------------------------

template <typename PointT = pcl::PointXYZ>
inline typename pcl::PointCloud<PointT>::Ptr
generateStandardPointCloud(std::size_t num_points,
                           uint32_t seed = 42,
                           float extent = 10.0f)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<PointT>>();
  cloud->width = static_cast<uint32_t>(num_points);
  cloud->height = 1;
  cloud->is_dense = true;
  cloud->points.resize(num_points);

  std::mt19937 gen(seed);
  std::uniform_real_distribution<float> dist(-extent, extent);

  for (std::size_t i = 0; i < num_points; ++i) {
    cloud->points[i].x = dist(gen);
    cloud->points[i].y = dist(gen);
    cloud->points[i].z = dist(gen);
  }
  return cloud;
}

// ---------------------------------------------------------------------------
// 4. Standard Benchmark Throughput Counters
// ---------------------------------------------------------------------------

inline void
setThroughputCounters(benchmark::State& state,
                      std::size_t items_processed,
                      const std::string& item_name = "points")
{
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(items_processed));
  state.counters[item_name + "_per_sec"] =
      benchmark::Counter(static_cast<double>(items_processed),
                         benchmark::Counter::kIsIterationInvariantRate);
}

} // namespace benchmarks
} // namespace pcl
