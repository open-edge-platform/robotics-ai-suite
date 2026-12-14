/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Multi-Backend Real-World Bag Replay Benchmark Driver    *
 * Pure C++17 consumer of libdlio.so (no SYCL/PCL headers) *
 *                                                         *
 ***********************************************************/

#include <dlio/odometry.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#include <time.h>
#endif

namespace
{

#pragma pack(push, 1)
struct PackedPoint
{
  float x;
  float y;
  float z;
  float intensity;
  float time_offset_s;
  std::uint32_t t_ns;
};
#pragma pack(pop)

struct PendingScan
{
  double stamp{0.0};
  std::vector<dlio::LidarPoint> pts;
};

struct CliOptions
{
  std::string bin_path;
  std::string label;
  double lookahead_ms{55.0};
  double calib_time{3.0};
  bool imu_calibrate{true};
  bool calibrate_gyro{true};
  bool calibrate_accel{true};
  bool gravity_align{true};
  bool deskew{true};
  double vf_res{0.25};
  double crop_size{1.0};
  double deadline_hz{20.0};
  double pace_hz{0.0};
  std::size_t max_scans{0};
  bool profile_markers{false};
  dlio::Vec3 base_to_imu_t{0.0f, 0.0f, 0.0f};
  int gpu_threads{2};
  bool markdown{false};
  std::vector<std::string> backends_filter;
};

double readProcessCpuMs()
{
#ifdef __linux__
  struct timespec ts{};
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) {
    return static_cast<double>(ts.tv_sec) * 1000.0 + static_cast<double>(ts.tv_nsec) * 1e-6;
  }
#endif
  return 0.0;
}

double computePercentile(std::vector<double> v, double p)
{
  if (v.empty()) {
    return 0.0;
  }
  std::sort(v.begin(), v.end());
  const double pos = (p / 100.0) * static_cast<double>(v.size() - 1);
  const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
  const std::size_t hi = std::min(v.size() - 1, lo + 1);
  const double frac = pos - static_cast<double>(lo);
  return v[lo] * (1.0 - frac) + v[hi] * frac;
}

dlio::LidarSensorType sensorFromCode(std::uint32_t code)
{
  switch (code) {
    case 0:
      return dlio::LidarSensorType::Ouster;
    case 1:
      return dlio::LidarSensorType::Velodyne;
    case 2:
      return dlio::LidarSensorType::Hesai;
    case 3:
      return dlio::LidarSensorType::Livox;
    default:
      return dlio::LidarSensorType::Unknown;
  }
}

struct BackendSpec
{
  std::string id;
  std::string label;
  dlio::BackendType backend;
  int gpu_index{0};
  int threads{2};
};

struct RunResult
{
  std::string id;
  std::string label;
  std::string device_name;
  std::size_t processed{0};
  std::size_t converged{0};
  std::size_t kfs{0};
  std::size_t deadline_misses{0};
  double avg_filt{0.0};
  double avg_submap{0.0};
  double deskew_ms{0.0};
  double voxel_ms{0.0};
  double cov_ms{0.0};
  double align_ms{0.0};
  double submap_ms{0.0};
  double mean_ms{0.0};
  double p50_ms{0.0};
  double p95_ms{0.0};
  double p99_ms{0.0};
  double max_ms{0.0};
  double avg_cpu_cores{0.0};
  double peak_rss_mb{0.0};
  double path_len{0.0};
  std::vector<dlio::Pose> poses;
};

bool parseVec3(const std::string & s, dlio::Vec3 & out)
{
  std::stringstream ss(s);
  std::string item;
  float vals[3] = {0.0f, 0.0f, 0.0f};
  int idx = 0;
  while (std::getline(ss, item, ',') && idx < 3) {
    vals[idx++] = std::stof(item);
  }
  if (idx != 3) {
    return false;
  }
  out = {vals[0], vals[1], vals[2]};
  return true;
}

RunResult runBackend(const BackendSpec & spec, const CliOptions & opts)
{
  std::ifstream in(opts.bin_path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("Cannot open binary bag stream: " + opts.bin_path);
  }

  char magic[4] = {};
  std::uint32_t sensor_code = 0;
  in.read(magic, 4);
  in.read(reinterpret_cast<char *>(&sensor_code), sizeof(sensor_code));
  if (std::memcmp(magic, "DLB1", 4) != 0) {
    throw std::runtime_error("Invalid binary bag magic (expected DLB1): " + opts.bin_path);
  }
  const dlio::LidarSensorType sensor = sensorFromCode(sensor_code);

  dlio::OdometryConfig cfg;
  cfg.backend = spec.backend;
  cfg.gpu_device_index = spec.gpu_index;
  cfg.allow_cpu_fallback = false;
  cfg.num_threads = spec.threads;
  cfg.imu_calibrate = opts.imu_calibrate;
  cfg.calibrate_gyro = opts.calibrate_gyro;
  cfg.calibrate_accel = opts.calibrate_accel;
  cfg.gravity_align = opts.gravity_align;
  cfg.imu_calib_time = opts.calib_time;
  cfg.deskew = opts.deskew;
  cfg.vf_use = true;
  cfg.vf_res = opts.vf_res;
  cfg.crop_size = opts.crop_size;
  cfg.adaptive_params = true;
  cfg.extrinsics.base_to_imu.translation = opts.base_to_imu_t;

  dlio::Odometry odom(cfg);

  RunResult out;
  out.id = spec.id;
  out.label = spec.label;
  out.device_name = odom.activeDeviceName();

  const double lookahead_s = opts.lookahead_ms * 1e-3;
  const double deadline_ms = (opts.deadline_hz > 0.0) ? (1000.0 / opts.deadline_hz) : 50.0;

  std::vector<PackedPoint> raw_buf;
  std::deque<PendingScan> pending;
  std::vector<double> totals;
  totals.reserve(6000);
  out.poses.reserve(6000);

  double wall_ms = 0.0;
  double cpu_ms = 0.0;
  bool window_started = false;
  const auto pace_period = (opts.pace_hz > 0.0)
                             ? std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                 std::chrono::duration<double>(1.0 / opts.pace_hz))
                             : std::chrono::steady_clock::duration::zero();
  std::chrono::steady_clock::time_point next_tick{};

  auto dispatch_scan = [&](PendingScan && sc) {
    if (!window_started && out.processed == 1) {
      window_started = true;
      next_tick = std::chrono::steady_clock::now();
      if (opts.profile_markers) {
        std::cout << "[PROFILE_WINDOW_START] " << spec.id << std::endl;
      }
    }
    const auto w0 = std::chrono::steady_clock::now();
    const double c0 = readProcessCpuMs();
    const auto fb = odom.processScan(sc.stamp, sc.pts, sensor);
    const double c1 = readProcessCpuMs();
    const auto w1 = std::chrono::steady_clock::now();

    if (fb.filtered_points > 0) {
      out.processed++;
      if (fb.converged) {
        out.converged++;
      }
      if (out.processed > 1) {
        wall_ms += std::chrono::duration<double, std::milli>(w1 - w0).count();
        cpu_ms += std::max(0.0, c1 - c0);
        out.avg_filt += static_cast<double>(fb.filtered_points);
        out.avg_submap += static_cast<double>(fb.submap_points);
        out.deskew_ms += fb.deskew_ms;
        out.voxel_ms += fb.voxel_ms;
        out.cov_ms += fb.source_cov_ms;
        out.align_ms += fb.gicp_align_ms;
        out.submap_ms += fb.keyframe_submap_ms;
        out.mean_ms += fb.total_frame_ms;
        totals.push_back(fb.total_frame_ms);
        if (fb.total_frame_ms > deadline_ms) {
          out.deadline_misses++;
        }
      }
      const auto st = odom.state();
      if (!out.poses.empty()) {
        const auto & pr = out.poses.back().position;
        const float dx = st.pose.position.x - pr.x;
        const float dy = st.pose.position.y - pr.y;
        const float dz = st.pose.position.z - pr.z;
        out.path_len += std::sqrt(dx * dx + dy * dy + dz * dz);
      }
      out.poses.push_back(st.pose);
    }

    if (window_started && opts.pace_hz > 0.0) {
      next_tick += pace_period;
      const auto now = std::chrono::steady_clock::now();
      if (next_tick > now) {
        std::this_thread::sleep_until(next_tick);
      } else {
        next_tick = now;
      }
    }
  };

  while (in.peek() != EOF) {
    if (opts.max_scans > 0 && out.processed >= opts.max_scans) {
      break;
    }
    std::uint8_t type = 0;
    in.read(reinterpret_cast<char *>(&type), 1);
    if (!in) {
      break;
    }
    double stamp = 0.0;
    in.read(reinterpret_cast<char *>(&stamp), sizeof(double));
    if (type == 1) {
      float vals[6];
      in.read(reinterpret_cast<char *>(vals), sizeof(vals));
      dlio::ImuSample imu;
      imu.timestamp = stamp;
      imu.angular_velocity = {vals[0], vals[1], vals[2]};
      imu.linear_acceleration = {vals[3], vals[4], vals[5]};
      odom.processImu(imu);

      while (!pending.empty() && stamp >= pending.front().stamp + lookahead_s) {
        if (opts.max_scans > 0 && out.processed >= opts.max_scans) {
          break;
        }
        PendingScan sc = std::move(pending.front());
        pending.pop_front();
        dispatch_scan(std::move(sc));
      }
    } else if (type == 2) {
      std::uint32_t n = 0;
      in.read(reinterpret_cast<char *>(&n), sizeof(n));
      raw_buf.resize(n);
      in.read(
        reinterpret_cast<char *>(raw_buf.data()),
        static_cast<std::streamsize>(n * sizeof(PackedPoint)));
      PendingScan sc;
      sc.stamp = stamp;
      sc.pts.resize(n);
      for (std::size_t i = 0; i < n; ++i) {
        sc.pts[i].x = raw_buf[i].x;
        sc.pts[i].y = raw_buf[i].y;
        sc.pts[i].z = raw_buf[i].z;
        sc.pts[i].intensity = raw_buf[i].intensity;
        sc.pts[i].time_offset_s = raw_buf[i].time_offset_s;
        sc.pts[i].t_ns = raw_buf[i].t_ns;
      }
      if (lookahead_s <= 0.0) {
        dispatch_scan(std::move(sc));
      } else {
        pending.push_back(std::move(sc));
      }
    }
  }

  if (window_started && opts.profile_markers) {
    std::cout << "[PROFILE_WINDOW_END] " << spec.id << " frames=" << totals.size() << std::endl;
  }

#ifdef __linux__
  struct rusage ru{};
  if (getrusage(RUSAGE_SELF, &ru) == 0) {
    out.peak_rss_mb = static_cast<double>(ru.ru_maxrss) / 1024.0;
  }
#endif

  const double n = std::max<double>(1.0, static_cast<double>(totals.size()));
  out.avg_filt /= n;
  out.avg_submap /= n;
  out.deskew_ms /= n;
  out.voxel_ms /= n;
  out.cov_ms /= n;
  out.align_ms /= n;
  out.submap_ms /= n;
  out.mean_ms /= n;
  out.p50_ms = computePercentile(totals, 50.0);
  out.p95_ms = computePercentile(totals, 95.0);
  out.p99_ms = computePercentile(totals, 99.0);
  out.max_ms = totals.empty() ? 0.0 : *std::max_element(totals.begin(), totals.end());
  out.avg_cpu_cores = (wall_ms > 0.0) ? (cpu_ms / wall_ms) : 0.0;
  out.kfs = odom.numKeyframes();

  std::cerr << "[done] " << out.label << " (" << out.device_name << "): mean=" << std::fixed
            << std::setprecision(2) << out.mean_ms << " ms (" << (1000.0 / out.mean_ms)
            << " Hz), p95=" << out.p95_ms << " ms, kfs=" << out.kfs
            << ", rss=" << std::setprecision(1) << out.peak_rss_mb
            << " MB, path=" << std::setprecision(2) << out.path_len << " m\n";
  return out;
}

void printUsage(const char * prog)
{
  std::cout
    << "Usage: " << prog << " --bin <stream.bin> [options]\n"
    << "  --label <text>            Dataset display title\n"
    << "  --lookahead-ms <ms>       IMU sweep-start lookahead (default: 55)\n"
    << "  --calib-time <sec>        IMU stationary calibration window (default: 3.0; 0 disables)\n"
    << "  --no-calib-bias           Keep gravity alignment, disable gyro/accel bias averaging\n"
    << "  --no-deskew               Disable motion deskewing\n"
    << "  --vf-res <m>              VoxelGrid leaf size (default: 0.25)\n"
    << "  --crop-size <m>           CropBox half-extent (default: 1.0)\n"
    << "  --deadline-hz <hz>        Target scan rate for deadline misses (default: 20)\n"
    << "  --pace-hz <hz>            Pace scan loop at real-time rate (default: 0 = unpaced)\n"
    << "  --max-scans <N>           Stop after N processed scans (default: 0 = all)\n"
    << "  --profile-markers         Emit [PROFILE_WINDOW_START/END] markers\n"
    << "  --extrinsics-imu x,y,z    base_link -> IMU translation in meters\n"
    << "  --gpu-threads <N>         Host threads for GPU backends (default: 2)\n"
    << "  --backend <id>            Filter backend id (repeatable, e.g. cpu_8t, oneapi_gpu)\n"
    << "  --markdown                Emit GitHub-flavored Markdown table\n";
}

}  // namespace

int main(int argc, char ** argv)
{
  CliOptions opts;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--bin" && i + 1 < argc) {
      opts.bin_path = argv[++i];
    } else if (arg == "--label" && i + 1 < argc) {
      opts.label = argv[++i];
    } else if (arg == "--lookahead-ms" && i + 1 < argc) {
      opts.lookahead_ms = std::stod(argv[++i]);
    } else if (arg == "--calib-time" && i + 1 < argc) {
      opts.calib_time = std::stod(argv[++i]);
      if (opts.calib_time <= 0.0) {
        opts.imu_calibrate = false;
      }
    } else if (arg == "--no-calib-bias") {
      opts.calibrate_gyro = false;
      opts.calibrate_accel = false;
    } else if (arg == "--no-deskew") {
      opts.deskew = false;
    } else if (arg == "--vf-res" && i + 1 < argc) {
      opts.vf_res = std::stod(argv[++i]);
    } else if (arg == "--crop-size" && i + 1 < argc) {
      opts.crop_size = std::stod(argv[++i]);
    } else if (arg == "--deadline-hz" && i + 1 < argc) {
      opts.deadline_hz = std::stod(argv[++i]);
    } else if (arg == "--pace-hz" && i + 1 < argc) {
      opts.pace_hz = std::stod(argv[++i]);
    } else if (arg == "--max-scans" && i + 1 < argc) {
      opts.max_scans = static_cast<std::size_t>(std::stoull(argv[++i]));
    } else if (arg == "--profile-markers") {
      opts.profile_markers = true;
    } else if (arg == "--extrinsics-imu" && i + 1 < argc) {
      if (!parseVec3(argv[++i], opts.base_to_imu_t)) {
        std::cerr << "Invalid --extrinsics-imu format (expected x,y,z)\n";
        return 1;
      }
    } else if (arg == "--gpu-threads" && i + 1 < argc) {
      opts.gpu_threads = std::stoi(argv[++i]);
    } else if (arg == "--backend" && i + 1 < argc) {
      opts.backends_filter.push_back(argv[++i]);
    } else if (arg == "--markdown") {
      opts.markdown = true;
    } else if (arg == "-h" || arg == "--help") {
      printUsage(argv[0]);
      return 0;
    }
  }

  if (opts.bin_path.empty()) {
    printUsage(argv[0]);
    return 1;
  }

  const int hw_threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
  std::vector<BackendSpec> specs;
  specs.push_back({"cpu_2t", "CPU OpenMP (2T)", dlio::BackendType::CpuOpenMP, 0, 2});
  if (hw_threads >= 8) {
    specs.push_back({"cpu_8t", "CPU OpenMP (8T)", dlio::BackendType::CpuOpenMP, 0, 8});
  }
  if (hw_threads > 8) {
    specs.push_back(
      {"cpu_all", "CPU OpenMP (" + std::to_string(hw_threads) + "T)", dlio::BackendType::CpuOpenMP,
       0, hw_threads});
  }

  for (const auto & dev : dlio::Odometry::availableDevices()) {
    if (dev.backend == dlio::BackendType::OneApiCpu) {
      specs.push_back(
        {dev.id, "oneAPI CPU (" + std::to_string(hw_threads) + "T)", dlio::BackendType::OneApiCpu,
         0, hw_threads});
    } else if (dev.backend == dlio::BackendType::OneApiGpu) {
      std::string lbl = (dev.device_index == 0)
                          ? ("oneAPI GPU (" + std::to_string(opts.gpu_threads) + "T)")
                          : ("oneAPI GPU_" + std::to_string(dev.device_index) + " (" +
                             std::to_string(opts.gpu_threads) + "T)");
      specs.push_back(
        {dev.id, lbl, dlio::BackendType::OneApiGpu, dev.device_index, opts.gpu_threads});
    }
  }

  if (!opts.backends_filter.empty()) {
    std::vector<BackendSpec> filtered;
    for (const auto & s : specs) {
      if (
        std::find(opts.backends_filter.begin(), opts.backends_filter.end(), s.id) !=
        opts.backends_filter.end()) {
        filtered.push_back(s);
      }
    }
    specs = std::move(filtered);
  }

  std::vector<RunResult> results;
  for (const auto & s : specs) {
    try {
      results.push_back(runBackend(s, opts));
    } catch (const std::exception & ex) {
      std::cerr << "[skip] " << s.label << ": " << ex.what() << "\n";
    }
  }

  if (results.empty()) {
    std::cerr << "No backends completed.\n";
    return 1;
  }

  // Prefer CPU 8T (or first CPU result) as accuracy reference
  const RunResult * ref = &results.front();
  for (const auto & r : results) {
    if (r.id == "cpu_8t") {
      ref = &r;
      break;
    }
  }

  const std::string title = opts.label.empty() ? opts.bin_path : opts.label;
  const double deadline_ms = (opts.deadline_hz > 0.0) ? (1000.0 / opts.deadline_hz) : 50.0;

  std::cout << "\n=== " << title << " ===\n";
  std::cout << "Avg active points/scan: ~" << static_cast<int>(ref->avg_filt)
            << " | Avg submap points: ~" << static_cast<int>(ref->avg_submap)
            << " | Deadline: " << std::fixed << std::setprecision(1) << deadline_ms << " ms ("
            << opts.deadline_hz << " Hz)\n\n";

  if (opts.markdown) {
    std::cout << "| Backend | Device | Conv | KFs | Deskew | Voxel | SrcCov | Align | Submap | "
                 "Mean | p95 | p99 | Rate | Cores | Misses | Mean ATE | EndDist |\n"
              << "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"
                 "---:|\n";
  } else {
    std::cout << std::left << std::setw(18) << "Backend" << std::right << std::setw(10) << "Conv"
              << std::setw(5) << "KFs" << std::setw(7) << "Deskew" << std::setw(7) << "Voxel"
              << std::setw(7) << "SrcCov" << std::setw(7) << "Align" << std::setw(7) << "Submap"
              << std::setw(7) << "Mean" << std::setw(7) << "p95" << std::setw(7) << "p99"
              << std::setw(8) << "Rate" << std::setw(7) << "Cores" << std::setw(7) << "Miss"
              << std::setw(9) << "MeanATE" << std::setw(9) << "EndDist" << "\n";
    std::cout << std::string(136, '-') << "\n";
  }

  for (const auto & r : results) {
    double sum_ate = 0.0;
    const std::size_t m = std::min(ref->poses.size(), r.poses.size());
    for (std::size_t i = 0; i < m; ++i) {
      const float dx = r.poses[i].position.x - ref->poses[i].position.x;
      const float dy = r.poses[i].position.y - ref->poses[i].position.y;
      const float dz = r.poses[i].position.z - ref->poses[i].position.z;
      sum_ate += std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    const double mean_ate = m ? (sum_ate / static_cast<double>(m)) : 0.0;
    const auto & ep = r.poses.empty() ? dlio::Vec3{} : r.poses.back().position;
    const double end_dist = std::sqrt(ep.x * ep.x + ep.y * ep.y + ep.z * ep.z);

    if (opts.markdown) {
      std::cout << "| " << r.label << " | " << r.device_name << " | " << r.converged << "/"
                << r.processed << " | " << r.kfs << " | " << std::fixed << std::setprecision(2)
                << r.deskew_ms << " ms | " << r.voxel_ms << " ms | " << r.cov_ms << " ms | "
                << r.align_ms << " ms | " << r.submap_ms << " ms | **" << r.mean_ms << " ms** | "
                << r.p95_ms << " ms | " << r.p99_ms << " ms | " << std::setprecision(1)
                << (1000.0 / r.mean_ms) << " Hz | " << std::setprecision(2) << r.avg_cpu_cores
                << "c | " << r.deadline_misses << " | " << std::setprecision(4) << mean_ate
                << " m | " << std::setprecision(3) << end_dist << " m |\n";
    } else {
      std::cout << std::left << std::setw(18) << r.label << std::right << std::setw(5)
                << r.converged << "/" << std::setw(4) << r.processed << std::setw(5) << r.kfs
                << std::fixed << std::setprecision(2) << std::setw(7) << r.deskew_ms << std::setw(7)
                << r.voxel_ms << std::setw(7) << r.cov_ms << std::setw(7) << r.align_ms
                << std::setw(7) << r.submap_ms << std::setw(7) << r.mean_ms << std::setw(7)
                << r.p95_ms << std::setw(7) << r.p99_ms << std::setw(7) << (1000.0 / r.mean_ms)
                << "Hz" << std::setw(6) << r.avg_cpu_cores << "c" << std::setw(7)
                << r.deadline_misses << std::setprecision(4) << std::setw(8) << mean_ate << "m"
                << std::setprecision(3) << std::setw(8) << end_dist << "m\n";
    }
  }

  std::cout << "\nFinal poses & path lengths:\n";
  for (const auto & r : results) {
    const auto & p = r.poses.empty() ? dlio::Vec3{} : r.poses.back().position;
    std::cout << "  " << std::left << std::setw(18) << r.label << " [" << r.device_name
              << "]  path=" << std::fixed << std::setprecision(2) << r.path_len << "m  final=["
              << std::setprecision(3) << p.x << ", " << p.y << ", " << p.z << "]\n";
  }

  return 0;
}
