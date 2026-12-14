/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * DLIO Comparative Trajectory Benchmark CLI Runner        *
 *                                                         *
 ***********************************************************/

#include "dlio/benchmark_harness.h"
#include "dlio/odom_cpu.h"
#include "dlio/oneapi/odom_oneapi.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#endif

namespace
{

struct RunSummary
{
  std::string backend_name;
  std::string backend_id;
  std::string device_desc;
  std::size_t raw_pts{0};
  std::size_t avg_filtered_pts{0};
  std::size_t steady_frames{0};
  double avg_preprocess_ms{0.0};
  double avg_deskew_ms{0.0};
  double avg_voxel_ms{0.0};
  double avg_source_cov_ms{0.0};
  double avg_gicp_align_ms{0.0};
  double avg_submap_ms{0.0};
  double avg_total_ms{0.0};
  double p50_ms{0.0};
  double p95_ms{0.0};
  double p99_ms{0.0};
  double max_ms{0.0};
  double stddev_ms{0.0};
  std::size_t deadline_misses_10hz{0};
  std::size_t deadline_misses_20hz{0};
  double effective_hz{0.0};
  double steady_wall_ms{0.0};
  double paced_wall_ms{0.0};
  double avg_cpu_cores{0.0};
  double peak_rss_mb{0.0};
  long minor_faults{0};
  long major_faults{0};
  long vol_ctx_switches{0};
  long invol_ctx_switches{0};
  Eigen::Vector3f final_pos{Eigen::Vector3f::Zero()};
  Eigen::Quaternionf final_quat{Eigen::Quaternionf::Identity()};
  double pos_err_vs_ref{0.0};
  std::size_t keyframes{0};
};

double computePercentile(std::vector<double> vals, double pct)
{
  if (vals.empty()) {
    return 0.0;
  }
  std::sort(vals.begin(), vals.end());
  const double pos = (pct / 100.0) * static_cast<double>(vals.size() - 1);
  const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
  const std::size_t hi = std::min(vals.size() - 1, lo + 1);
  const double frac = pos - static_cast<double>(lo);
  return vals[lo] * (1.0 - frac) + vals[hi] * frac;
}

template <typename OdomT>
RunSummary executeSequence(
  const std::string & name, const std::string & backend_id, const std::string & device_desc,
  OdomT & odom, const dlio::benchmarks::LidarInertialSequence & seq, double pace_hz = 0.0,
  bool emit_markers = false, double soak_sec = 0.0)
{
  double steady_wall_ms = 0.0;
  double steady_cpu_ms = 0.0;

#ifdef __linux__
  struct rusage ru_start{};
  struct rusage ru_end{};
#endif

  std::chrono::steady_clock::time_point paced_start{};
  std::chrono::steady_clock::time_point paced_end{};
  std::chrono::steady_clock::time_point next_tick{};
  std::chrono::steady_clock::time_point bucket_start{};
  const auto period = (pace_hz > 0.0)
                        ? std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                            std::chrono::duration<double>(1.0 / pace_hz))
                        : std::chrono::steady_clock::duration::zero();

  bool window_started = false;
  std::vector<double> frame_totals;
  std::vector<double> bucket_totals;
  double sum_filt = 0.0;
  double sum_prep = 0.0, sum_deskew = 0.0, sum_voxel = 0.0;
  double sum_cov = 0.0, sum_align = 0.0, sum_submap = 0.0, sum_total = 0.0;
  std::size_t miss_10hz = 0, miss_20hz = 0;
  std::size_t raw_pts = seq.scans.empty() ? 0 : seq.scans.front().second->size();
  int pass = 0;

  while (true) {
    if (pass > 0) {
      odom.reset();
    }
    std::size_t imu_idx = 0;

    for (std::size_t s_idx = 0; s_idx < seq.scans.size(); ++s_idx) {
      const bool is_steady_frame = (seq.scans.size() == 1 || s_idx >= 1);
      if (!window_started && is_steady_frame) {
#ifdef __linux__
        getrusage(RUSAGE_SELF, &ru_start);
#endif
        paced_start = std::chrono::steady_clock::now();
        next_tick = paced_start;
        bucket_start = paced_start;
        window_started = true;
        if (emit_markers) {
          std::cout << "[PROFILE_WINDOW_START] " << backend_id << std::endl;
        }
      }

      const auto & scan_pair = seq.scans[s_idx];
      const double scan_end_time = scan_pair.first + 0.10;
      while (imu_idx < seq.imu_samples.size() && seq.imu_samples[imu_idx].stamp <= scan_end_time) {
        odom.processImu(seq.imu_samples[imu_idx]);
        imu_idx++;
      }
      const auto w0 = std::chrono::steady_clock::now();
      const double c0 = dlio::benchmarks::readProcessCpuTimeMs();
      const auto fb = odom.processScan(scan_pair.first, scan_pair.second, dlio::SensorType::OUSTER);
      const double c1 = dlio::benchmarks::readProcessCpuTimeMs();
      const auto w1 = std::chrono::steady_clock::now();

      if (is_steady_frame) {
        steady_wall_ms += std::chrono::duration<double, std::milli>(w1 - w0).count();
        steady_cpu_ms += std::max(0.0, c1 - c0);
        sum_filt += static_cast<double>(fb.filtered_points);
        sum_prep += fb.preprocess_ms;
        sum_deskew += fb.deskew_ms;
        sum_voxel += fb.voxel_ms;
        sum_cov += fb.source_cov_ms;
        sum_align += fb.gicp_align_ms;
        sum_submap += fb.keyframe_submap_ms;
        sum_total += fb.total_frame_ms;
        frame_totals.push_back(fb.total_frame_ms);
        bucket_totals.push_back(fb.total_frame_ms);
        if (fb.total_frame_ms > 100.0) {
          miss_10hz++;
        }
        if (fb.total_frame_ms > 50.0) {
          miss_20hz++;
        }

        if (pace_hz > 0.0 && (soak_sec > 0.0 || s_idx + 1 < seq.scans.size())) {
          next_tick += period;
          if (std::chrono::steady_clock::now() < next_tick) {
            std::this_thread::sleep_until(next_tick);
          }
        }

        const auto now = std::chrono::steady_clock::now();
        if (soak_sec > 0.0) {
          const double bucket_elapsed_s = std::chrono::duration<double>(now - bucket_start).count();
          const double total_elapsed_s = std::chrono::duration<double>(now - paced_start).count();
          if ((bucket_elapsed_s >= 15.0 || total_elapsed_s >= soak_sec) && !bucket_totals.empty()) {
            const double b_mean = std::accumulate(bucket_totals.begin(), bucket_totals.end(), 0.0) /
                                  static_cast<double>(bucket_totals.size());
            const double b_p95 = computePercentile(bucket_totals, 95.0);
            const double b_p99 = computePercentile(bucket_totals, 99.0);
            const double b_max = *std::max_element(bucket_totals.begin(), bucket_totals.end());
            if (emit_markers) {
              std::cout << "[SOAK_BUCKET] t_s=" << std::fixed << std::setprecision(1)
                        << total_elapsed_s << " frames=" << bucket_totals.size()
                        << " mean_ms=" << std::setprecision(2) << b_mean << " p95_ms=" << b_p95
                        << " p99_ms=" << b_p99 << " max_ms=" << b_max << std::endl;
            }
            bucket_totals.clear();
            bucket_start = now;
          }
          if (total_elapsed_s >= soak_sec) {
            break;
          }
        }
      }
    }

    pass++;
    if (soak_sec <= 0.0) {
      break;
    }
    const double total_elapsed_s =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - paced_start).count();
    if (total_elapsed_s >= soak_sec) {
      break;
    }
  }

  paced_end = std::chrono::steady_clock::now();
  if (emit_markers && window_started) {
    std::cout << "[PROFILE_WINDOW_END] " << backend_id << std::endl;
  }
#ifdef __linux__
  getrusage(RUSAGE_SELF, &ru_end);
#endif

  RunSummary summary;
  summary.backend_name = name;
  summary.backend_id = backend_id;
  summary.device_desc = device_desc;
  summary.keyframes = odom.getNumKeyframes();
  summary.final_pos = odom.getState().p;
  summary.final_quat = odom.getState().q;
  summary.steady_wall_ms = steady_wall_ms;
  summary.paced_wall_ms =
    window_started ? std::chrono::duration<double, std::milli>(paced_end - paced_start).count()
                   : 0.0;
  const double denom_ms =
    (pace_hz > 0.0 && summary.paced_wall_ms > 0.0) ? summary.paced_wall_ms : steady_wall_ms;
  summary.avg_cpu_cores = (denom_ms > 0.0) ? (steady_cpu_ms / denom_ms) : 0.0;

#ifdef __linux__
  summary.peak_rss_mb = static_cast<double>(ru_end.ru_maxrss) / 1024.0;
  summary.minor_faults = ru_end.ru_minflt - ru_start.ru_minflt;
  summary.major_faults = ru_end.ru_majflt - ru_start.ru_majflt;
  summary.vol_ctx_switches = ru_end.ru_nvcsw - ru_start.ru_nvcsw;
  summary.invol_ctx_switches = ru_end.ru_nivcsw - ru_start.ru_nivcsw;
#endif

  summary.raw_pts = raw_pts;
  summary.steady_frames = frame_totals.size();
  summary.deadline_misses_10hz = miss_10hz;
  summary.deadline_misses_20hz = miss_20hz;

  if (!frame_totals.empty()) {
    const double n = static_cast<double>(frame_totals.size());
    summary.avg_filtered_pts = static_cast<std::size_t>(sum_filt / n);
    summary.avg_preprocess_ms = sum_prep / n;
    summary.avg_deskew_ms = sum_deskew / n;
    summary.avg_voxel_ms = sum_voxel / n;
    summary.avg_source_cov_ms = sum_cov / n;
    summary.avg_gicp_align_ms = sum_align / n;
    summary.avg_submap_ms = sum_submap / n;
    summary.avg_total_ms = sum_total / n;
    summary.effective_hz = (summary.avg_total_ms > 0.0) ? (1000.0 / summary.avg_total_ms) : 0.0;
    summary.p50_ms = computePercentile(frame_totals, 50.0);
    summary.p95_ms = computePercentile(frame_totals, 95.0);
    summary.p99_ms = computePercentile(frame_totals, 99.0);
    summary.max_ms = *std::max_element(frame_totals.begin(), frame_totals.end());
    double sq_diff = 0.0;
    for (double v : frame_totals) {
      const double d = v - summary.avg_total_ms;
      sq_diff += d * d;
    }
    summary.stddev_ms = (n > 1.0) ? std::sqrt(sq_diff / (n - 1.0)) : 0.0;
  }

  return summary;
}

struct SensorTier
{
  std::size_t raw_points;
  const char * label;
};

bool matchesBackendFilter(const std::string & filter, const std::string & id)
{
  if (filter.empty() || filter == "all") {
    return true;
  }
  return filter == id;
}

std::string jsonEscape(const std::string & s)
{
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
    }
    out.push_back(c);
  }
  return out;
}

void writeSummaryJson(
  const std::string & path, const std::vector<RunSummary> & results, double pace_hz,
  int max_threads, bool pin_cores)
{
  std::ofstream ofs(path);
  if (!ofs) {
    std::cerr << "Warning: failed to write JSON output to " << path << "\n";
    return;
  }
  ofs << std::fixed << std::setprecision(4);
  ofs << "{\n";
  ofs << "  \"pace_hz\": " << pace_hz << ",\n";
  ofs << "  \"max_threads\": " << max_threads << ",\n";
  ofs << "  \"pin_cores\": " << (pin_cores ? "true" : "false") << ",\n";
  ofs << "  \"results\": [\n";
  for (std::size_t i = 0; i < results.size(); ++i) {
    const auto & r = results[i];
    ofs << "    {\n";
    ofs << "      \"backend_name\": \"" << jsonEscape(r.backend_name) << "\",\n";
    ofs << "      \"backend_id\": \"" << jsonEscape(r.backend_id) << "\",\n";
    ofs << "      \"device_desc\": \"" << jsonEscape(r.device_desc) << "\",\n";
    ofs << "      \"raw_pts\": " << r.raw_pts << ",\n";
    ofs << "      \"avg_filtered_pts\": " << r.avg_filtered_pts << ",\n";
    ofs << "      \"steady_frames\": " << r.steady_frames << ",\n";
    ofs << "      \"avg_preprocess_ms\": " << r.avg_preprocess_ms << ",\n";
    ofs << "      \"avg_deskew_ms\": " << r.avg_deskew_ms << ",\n";
    ofs << "      \"avg_voxel_ms\": " << r.avg_voxel_ms << ",\n";
    ofs << "      \"avg_source_cov_ms\": " << r.avg_source_cov_ms << ",\n";
    ofs << "      \"avg_gicp_align_ms\": " << r.avg_gicp_align_ms << ",\n";
    ofs << "      \"avg_submap_ms\": " << r.avg_submap_ms << ",\n";
    ofs << "      \"avg_total_ms\": " << r.avg_total_ms << ",\n";
    ofs << "      \"p50_ms\": " << r.p50_ms << ",\n";
    ofs << "      \"p95_ms\": " << r.p95_ms << ",\n";
    ofs << "      \"p99_ms\": " << r.p99_ms << ",\n";
    ofs << "      \"max_ms\": " << r.max_ms << ",\n";
    ofs << "      \"stddev_ms\": " << r.stddev_ms << ",\n";
    ofs << "      \"deadline_misses_10hz\": " << r.deadline_misses_10hz << ",\n";
    ofs << "      \"deadline_misses_20hz\": " << r.deadline_misses_20hz << ",\n";
    ofs << "      \"effective_hz\": " << r.effective_hz << ",\n";
    ofs << "      \"steady_wall_ms\": " << r.steady_wall_ms << ",\n";
    ofs << "      \"paced_wall_ms\": " << r.paced_wall_ms << ",\n";
    ofs << "      \"avg_cpu_cores\": " << r.avg_cpu_cores << ",\n";
    ofs << "      \"peak_rss_mb\": " << r.peak_rss_mb << ",\n";
    ofs << "      \"minor_faults\": " << r.minor_faults << ",\n";
    ofs << "      \"major_faults\": " << r.major_faults << ",\n";
    ofs << "      \"vol_ctx_switches\": " << r.vol_ctx_switches << ",\n";
    ofs << "      \"invol_ctx_switches\": " << r.invol_ctx_switches << ",\n";
    ofs << "      \"pos_err_vs_ref\": " << r.pos_err_vs_ref << ",\n";
    ofs << "      \"keyframes\": " << r.keyframes << "\n";
    ofs << "    }" << (i + 1 < results.size() ? "," : "") << "\n";
  }
  ofs << "  ]\n";
  ofs << "}\n";
}

std::vector<RunSummary> runSingleTier(
  std::size_t points_per_scan, const std::string & tier_label, int num_scans,
  const dlio::OdometryParams & params, std::vector<dlio::benchmarks::DeviceTarget> & devices,
  int max_threads, bool pin_cores, bool do_warmup, const std::string & backend_filter = "all",
  double pace_hz = 0.0, bool emit_markers = false, double soak_sec = 0.0)
{
  std::cout
    << "\n================================================================================\n";
  std::cout << "  Sensor Tier: " << tier_label << " (" << points_per_scan << " raw pts/scan, "
            << num_scans << " scans @ 10 Hz";
  if (max_threads > 0) {
    std::cout << ", Thread Cap: " << max_threads
              << (pin_cores ? " [Core-Pinned]" : " [Pool-Capped]");
  }
  if (pace_hz > 0.0) {
    std::cout << ", Paced: " << pace_hz << " Hz";
  }
  if (soak_sec > 0.0) {
    std::cout << ", Soak: " << soak_sec << " s";
  }
  std::cout << ")\n";
  std::cout << "================================================================================\n";

  auto sequence =
    dlio::benchmarks::generateSyntheticSequence(num_scans, points_per_scan, 10.0, 400.0, 0.5);

  std::vector<RunSummary> results;
  const int hw_threads = dlio::benchmarks::detectHardwareThreads();

  // Determine which Reference CPU thread counts to evaluate
  std::vector<int> cpu_thread_configs;
  if (backend_filter == "cpu_1t") {
    cpu_thread_configs = {1};
  } else if (backend_filter == "cpu_2t") {
    cpu_thread_configs = {2};
  } else if (backend_filter == "cpu_8t") {
    cpu_thread_configs = {8};
  } else if (backend_filter == "cpu_all") {
    cpu_thread_configs = {(max_threads > 0) ? max_threads : hw_threads};
  } else if (backend_filter == "all") {
    if (max_threads <= 0) {
      cpu_thread_configs = {1};
      if (hw_threads > 1 && 8 < hw_threads) {
        cpu_thread_configs.push_back(8);
      }
      if (hw_threads > 1) {
        cpu_thread_configs.push_back(hw_threads);
      }
    } else if (max_threads == 1) {
      cpu_thread_configs = {1};
    } else {
      cpu_thread_configs = {1, max_threads};
    }
  }

  for (int nt : cpu_thread_configs) {
    dlio::OdometryParams p_cpu = params;
    p_cpu.num_threads = nt;
    dlio::OdomCPU odom_cpu(p_cpu);
    const std::string label = "Reference CPU (" + std::to_string(nt) + "T)";
    const std::string bid = "cpu_" + std::to_string(nt) + "t";
    const std::string desc =
      "Classical PCL + nanoflann (" + std::to_string(nt) + (nt == 1 ? " thread)" : " threads)");
    std::cout << "-> Running " << label << "..." << std::endl;
    auto res =
      executeSequence(label, bid, desc, odom_cpu, sequence, pace_hz, emit_markers, soak_sec);
    if (!results.empty()) {
      res.pos_err_vs_ref = (res.final_pos - results.front().final_pos).norm();
    }
    results.push_back(res);
  }

  // 4. SYCL / oneAPI Devices (respecting max_threads on all host helper & TBB pools)
  const int host_helper_threads = (max_threads > 0) ? max_threads : 8;
  for (auto & dev : devices) {
    if (!matchesBackendFilter(backend_filter, dev.name)) {
      continue;
    }
    std::cout << "-> Running oneAPI (" << dev.name << ": " << dev.device_name << ")..."
              << std::endl;
    dlio::OdometryParams p_gpu = params;
    p_gpu.num_threads = host_helper_threads;
    dlio::oneapi::OdomOneAPI odom_gpu(p_gpu, dev.queue.get());

    if (do_warmup) {
      // Warmup up to 8 scans so all JIT kernels compile without extending long soak runs
      const int warmup_scans = std::min(num_scans, 8);
      std::size_t w_imu = 0;
      for (int idx = 0; idx < warmup_scans; ++idx) {
        while (w_imu < sequence.imu_samples.size() &&
               sequence.imu_samples[w_imu].stamp <= sequence.scans[idx].first + 0.1) {
          odom_gpu.processImu(sequence.imu_samples[w_imu++]);
        }
        odom_gpu.processScan(
          sequence.scans[idx].first, sequence.scans[idx].second, dlio::SensorType::OUSTER);
      }
      odom_gpu.reset();
    }

    auto res = executeSequence(
      "oneAPI (" + dev.name + ")", dev.name, dev.device_name, odom_gpu, sequence, pace_hz,
      emit_markers, soak_sec);
    if (!results.empty()) {
      res.pos_err_vs_ref = (res.final_pos - results.front().final_pos).norm();
    }
    results.push_back(res);
  }

  if (results.empty()) {
    std::cerr << "Warning: no backends matched filter '" << backend_filter << "'.\n";
    return results;
  }

  // When max_threads > 1, compute speedup relative to the capped multi-thread CPU baseline!
  const std::size_t ref_idx = (max_threads > 1 && results.size() > 1) ? 1 : 0;
  const double base_ms = results.empty() ? 1.0 : results[ref_idx].avg_total_ms;
  const std::string speedup_hdr =
    (ref_idx == 1) ? ("vs " + std::to_string(max_threads) + "T") : "vs 1T";

  std::cout << "\n  [Post-Voxel Active Points: ~" << results.front().avg_filtered_pts
            << " pts/scan | Leaf: " << (params.vf_use ? std::to_string(params.vf_res) + "m" : "OFF")
            << "]\n";
  std::cout << std::left << std::setw(22) << "Backend" << std::right << std::setw(8) << "Deskew"
            << std::setw(8) << "Voxel" << std::setw(11) << "SrcCov" << std::setw(11) << "GICPAlign"
            << std::setw(10) << "Total(ms)" << std::setw(9) << "Rate(Hz)" << std::setw(9)
            << speedup_hdr << std::setw(10) << "CPUCores" << std::setw(10) << "PoseDiff\n";
  std::cout << std::string(118, '-') << "\n";

  for (const auto & r : results) {
    const double speedup = (r.avg_total_ms > 0.0) ? (base_ms / r.avg_total_ms) : 0.0;
    std::cout << std::left << std::setw(22) << r.backend_name << std::right << std::fixed
              << std::setprecision(2) << std::setw(8) << r.avg_deskew_ms << std::setw(8)
              << r.avg_voxel_ms << std::setw(11) << r.avg_source_cov_ms << std::setw(11)
              << r.avg_gicp_align_ms << std::setw(10) << r.avg_total_ms << std::setw(9)
              << r.effective_hz << std::setw(8) << speedup << "x" << std::setw(9) << r.avg_cpu_cores
              << "c" << std::setprecision(4) << std::setw(9) << r.pos_err_vs_ref << "m\n";
  }
  std::cout << std::string(118, '-') << "\n";

  if (num_scans >= 20 || pace_hz > 0.0 || backend_filter != "all") {
    std::cout << "  Tail Latency & Memory Summary:\n";
    for (const auto & r : results) {
      std::cout << "    * " << std::left << std::setw(22) << r.backend_name << std::fixed
                << std::setprecision(2) << " p50=" << r.p50_ms << "ms  p95=" << r.p95_ms
                << "ms  p99=" << r.p99_ms << "ms  max=" << r.max_ms << "ms  sd=" << r.stddev_ms
                << "ms  PeakRSS=" << r.peak_rss_mb
                << "MB  Miss(10Hz/20Hz)=" << r.deadline_misses_10hz << "/" << r.deadline_misses_20hz
                << "\n";
    }
  }
  return results;
}

}  // namespace

int main(int argc, char ** argv)
{
  int num_scans = 15;
  std::size_t points_per_scan = 16384;
  bool run_sweep = false;
  bool vf_use = true;
  double vf_res = 0.25;
  int max_threads = 0;
  bool pin_cores = false;
  std::string backend_filter = "all";
  double pace_hz = 0.0;
  double soak_sec = 0.0;
  bool emit_markers = false;
  std::string json_out;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--scans" && i + 1 < argc) {
      num_scans = std::stoi(argv[++i]);
    } else if (arg == "--points" && i + 1 < argc) {
      points_per_scan = static_cast<std::size_t>(std::stoul(argv[++i]));
    } else if (
      (arg == "--max-threads" || arg == "--threads" || arg == "--cpu-threads") && i + 1 < argc) {
      max_threads = std::stoi(argv[++i]);
    } else if (arg == "--pin-cores") {
      pin_cores = true;
    } else if (arg == "--backend" && i + 1 < argc) {
      backend_filter = argv[++i];
    } else if (arg == "--pace-hz" && i + 1 < argc) {
      pace_hz = std::stod(argv[++i]);
    } else if (arg == "--soak-sec" && i + 1 < argc) {
      soak_sec = std::stod(argv[++i]);
    } else if (arg == "--profile-markers") {
      emit_markers = true;
    } else if (arg == "--json" && i + 1 < argc) {
      json_out = argv[++i];
    } else if (arg == "--sweep") {
      run_sweep = true;
      if (num_scans == 15) {
        num_scans = 8;  // Default 8 scans per tier for fast multi-tier sweeps
      }
    } else if (arg == "--voxel-leaf" && i + 1 < argc) {
      vf_res = std::stod(argv[++i]);
    } else if (arg == "--no-voxel") {
      vf_use = false;
    }
  }

  // Enforce global OpenMP + oneTBB + optional Linux CPU affinity cap before SYCL init
  dlio::benchmarks::ThreadBudgetGuard thread_guard(max_threads, pin_cores);

  dlio::OdometryParams params;
  params.imu_calib_time = 0.5;
  params.vf_use = vf_use;
  params.vf_res = vf_res;
  params.gicp_k_correspondences = 20;
  params.gicp_max_iter = 25;

  auto devices = dlio::benchmarks::getAvailableDevices();

  if (!run_sweep) {
    auto results = runSingleTier(
      points_per_scan, "Custom / Default Tier", num_scans, params, devices, max_threads, pin_cores,
      true, backend_filter, pace_hz, emit_markers, soak_sec);
    if (!json_out.empty()) {
      writeSummaryJson(json_out, results, pace_hz, max_threads, pin_cores);
    }
    std::cout << "\nHardware Targets Tested:\n";
    for (const auto & r : results) {
      std::cout << "  * " << std::left << std::setw(22) << r.backend_name << " : " << r.device_desc
                << " | Final Pose: [" << std::fixed << std::setprecision(3) << r.final_pos.x()
                << ", " << r.final_pos.y() << ", " << r.final_pos.z() << "]\n";
    }
    std::cout << std::endl;
    return 0;
  }

  const std::vector<SensorTier> tiers = {
    {16384, "16-Beam (VLP-16 / OS1-16)"},
    {32768, "32-Beam (XT32 / VLP-32C)"},
    {65536, "64-Beam (OS1-64 1024x64)"},
    {131072, "128-Beam (OS1-128 1024x128)"},
    {262144, "High-Res 128-Beam (2048x128)"}};

  std::vector<std::vector<RunSummary>> sweep_matrix;
  for (std::size_t t = 0; t < tiers.size(); ++t) {
    sweep_matrix.push_back(runSingleTier(
      tiers[t].raw_points, tiers[t].label, num_scans, params, devices, max_threads, pin_cores,
      t == 0, backend_filter, pace_hz, emit_markers));
  }

  if (!sweep_matrix.empty() && !sweep_matrix.front().empty()) {
    const std::size_t n_backends = sweep_matrix.front().size();

    auto printMatrix = [&](const std::string & title, auto metric_fn) {
      std::cout
        << "\n================================================================================\n";
      std::cout << "  " << title << "\n";
      std::cout
        << "================================================================================\n";
      std::cout << std::left << std::setw(24) << "Backend";
      for (std::size_t t = 0; t < tiers.size(); ++t) {
        std::string col = std::to_string(tiers[t].raw_points / 1024) + "k (" +
                          std::to_string(sweep_matrix[t].front().avg_filtered_pts / 1000) + "k)";
        std::cout << std::right << std::setw(15) << col;
      }
      std::cout << "\n" << std::string(24 + 15 * tiers.size(), '-') << "\n";

      for (std::size_t b = 0; b < n_backends; ++b) {
        std::cout << std::left << std::setw(24) << sweep_matrix[0][b].backend_name;
        for (std::size_t t = 0; t < tiers.size(); ++t) {
          std::cout << std::right << std::fixed << std::setprecision(2) << std::setw(15)
                    << metric_fn(sweep_matrix[t][b]);
        }
        std::cout << "\n";
      }
      std::cout << std::string(24 + 15 * tiers.size(), '-') << "\n";
    };

    printMatrix(
      "CONSOLIDATED CROSSOVER MATRIX: Total Frame Latency (ms) [Raw (Post-Voxel)]",
      [](const RunSummary & r) { return r.avg_total_ms; });

    printMatrix(
      "CONSOLIDATED CROSSOVER MATRIX: Source Covariances + 20-NN (ms)",
      [](const RunSummary & r) { return r.avg_source_cov_ms; });

    printMatrix(
      "CONSOLIDATED CROSSOVER MATRIX: Preprocessing [Crop + Deskew + Voxel] (ms)",
      [](const RunSummary & r) { return r.avg_preprocess_ms; });

    printMatrix(
      "CONSOLIDATED CROSSOVER MATRIX: Average Host CPU Cores Consumed",
      [](const RunSummary & r) { return r.avg_cpu_cores; });
  }

  return 0;
}
