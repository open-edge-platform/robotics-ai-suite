/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 * Functional & Numerical Parity Tests: CPU vs oneAPI GPU  *
 *                                                         *
 ***********************************************************/

#include "dlio/benchmark_harness.h"
#include "dlio/odom_cpu.h"
#include "dlio/oneapi/odom_oneapi.h"
#include "nano_gicp/nano_gicp.h"
#include "nano_gicp/oneapi/nano_gicp_oneapi.h"

#include <gtest/gtest.h>

namespace
{

TEST(DLIOParityTest, NanoGICPCovariancesAndAlignmentParity)
{
  auto target = dlio::benchmarks::generateStructuredWorldMap(8000, 123);

  Eigen::Affine3f true_tf = Eigen::Affine3f::Identity();
  true_tf.translation() << 0.15f, -0.10f, 0.04f;
  true_tf.rotate(Eigen::AngleAxisf(0.04f, Eigen::Vector3f::UnitZ()));

  auto source = pcl::make_shared<pcl::PointCloud<PointType>>();
  pcl::transformPointCloud(*target, *source, true_tf.matrix().inverse());

  // 1. Reference CPU NanoGICP
  nano_gicp::NanoGICP<PointType, PointType> gicp_cpu;
  gicp_cpu.setNumThreads(4);
  gicp_cpu.setCorrespondenceRandomness(20);
  gicp_cpu.setMaximumIterations(30);
  gicp_cpu.setInputSource(source);
  gicp_cpu.calculateSourceCovariances();
  gicp_cpu.setInputTarget(target);
  gicp_cpu.calculateTargetCovariances();

  pcl::PointCloud<PointType> aligned_cpu;
  gicp_cpu.align(aligned_cpu);
  ASSERT_TRUE(gicp_cpu.hasConverged());
  Eigen::Matrix4f T_cpu = gicp_cpu.getFinalTransformation();

  // 2. oneAPI GPU NanoGICP
  auto devices = dlio::benchmarks::getAvailableDevices();
  ASSERT_FALSE(devices.empty());

  for (auto & dev : devices) {
    if (!dev.is_gpu) continue;

    nano_gicp::oneapi::NanoGICPOneAPI<PointType, PointType> gicp_gpu;
    gicp_gpu.setQueue(*dev.queue);
    gicp_gpu.setCorrespondenceRandomness(20);
    gicp_gpu.setMaximumIterations(30);
    gicp_gpu.setInputSource(source);
    gicp_gpu.calculateSourceCovariances();
    gicp_gpu.setInputTarget(target);
    gicp_gpu.calculateTargetCovariances();

    // Check density parity
    EXPECT_NEAR(gicp_gpu.source_density_, gicp_cpu.source_density_, 1e-2f)
      << "Device: " << dev.device_name;

    pcl::PointCloud<PointType> aligned_gpu;
    gicp_gpu.align(aligned_gpu);
    EXPECT_TRUE(gicp_gpu.hasConverged()) << "Device: " << dev.device_name;

    Eigen::Matrix4f T_gpu = gicp_gpu.getFinalTransformation();
    float trans_err = (T_cpu.block<3, 1>(0, 3) - T_gpu.block<3, 1>(0, 3)).norm();
    EXPECT_LT(trans_err, 0.03f) << "Device: " << dev.device_name;
  }
}

TEST(DLIOParityTest, FullOdometryPipelineParity)
{
  dlio::OdometryParams params;
  params.imu_calib_time = 0.3;
  params.num_threads = 4;

  auto sequence = dlio::benchmarks::generateSyntheticSequence(8, 6000, 10.0, 400.0, 0.3);

  dlio::OdomCPU odom_cpu(params);
  std::size_t imu_idx = 0;
  for (const auto & s : sequence.scans) {
    while (imu_idx < sequence.imu_samples.size() &&
           sequence.imu_samples[imu_idx].stamp <= s.first + 0.1) {
      odom_cpu.processImu(sequence.imu_samples[imu_idx++]);
    }
    auto fb = odom_cpu.processScan(s.first, s.second, dlio::SensorType::OUSTER);
    EXPECT_TRUE(fb.converged);
  }

  auto devices = dlio::benchmarks::getAvailableDevices();
  for (auto & dev : devices) {
    if (!dev.is_gpu) continue;

    dlio::oneapi::OdomOneAPI odom_gpu(params, dev.queue.get());
    std::size_t g_imu_idx = 0;
    for (const auto & s : sequence.scans) {
      while (g_imu_idx < sequence.imu_samples.size() &&
             sequence.imu_samples[g_imu_idx].stamp <= s.first + 0.1) {
        odom_gpu.processImu(sequence.imu_samples[g_imu_idx++]);
      }
      auto fb = odom_gpu.processScan(s.first, s.second, dlio::SensorType::OUSTER);
      EXPECT_TRUE(fb.converged) << "Device: " << dev.device_name;
    }

    float pos_diff = (odom_cpu.getState().p - odom_gpu.getState().p).norm();
    EXPECT_LT(pos_diff, 0.25f) << "Trajectory drift too large on " << dev.device_name;
  }
}

}  // namespace
