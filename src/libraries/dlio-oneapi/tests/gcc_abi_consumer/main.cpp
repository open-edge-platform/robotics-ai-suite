/***********************************************************
 *                                                         *
 * Copyright (C) 2026 Intel Corporation                    *
 * SPDX-License-Identifier: Apache-2.0                     *
 *                                                         *
 ***********************************************************/

#include <dlio/odometry.hpp>

#include <cmath>
#include <iostream>

int main()
{
  const auto devices = dlio::Odometry::availableDevices();
  if (devices.empty()) {
    std::cerr << "No devices reported by dlio::Odometry::availableDevices()\n";
    return 1;
  }

  dlio::OdometryConfig cfg;
  cfg.backend = dlio::BackendType::Auto;
  cfg.imu_calib_time = 0.2;
  cfg.num_threads = 2;

  dlio::Odometry odom(cfg);
  for (int i = 0; i <= 60; ++i) {
    dlio::ImuSample s;
    s.timestamp = i * 0.005;
    s.linear_acceleration = {0.0f, 0.0f, 9.80665f};
    odom.processImu(s);
  }

  const auto st = odom.state();
  if (!st.imu_calibrated || !std::isfinite(st.pose.position.x)) {
    std::cerr << "IMU calibration failed in GCC ABI consumer\n";
    return 2;
  }

  std::cout << "GCC ABI consumer OK (active device: " << odom.activeDeviceName() << ")\n";
  return 0;
}
