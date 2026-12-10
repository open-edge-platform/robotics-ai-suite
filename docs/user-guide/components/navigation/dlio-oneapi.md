{/* Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0 */}

# Direct LiDAR-Inertial Odometry (DLIO) oneAPI Component

<Badge variant="primary">C++17</Badge> <Badge variant="info">oneAPI 2026.1+</Badge> <Badge variant="secondary">SYCL 2020</Badge> <Badge variant="success">Level Zero</Badge> <Badge variant="dark">ROS 2 Humble / Jazzy / Lyrical</Badge>

The **Direct LiDAR-Inertial Odometry (DLIO) oneAPI Component** (`libdlio` and `dlio_ros2`) delivers Intel® oneAPI and SYCL™ 2020 hardware acceleration for continuous-time 3D LiDAR-Inertial Odometry in the Intel® Robotics AI Suite for autonomous mobile robots (AMRs), automated guided vehicles (AGVs), and mobile manipulation platforms.

Built on the lightweight DLIO architecture ([Chen et al., ICRA 2023](https://github.com/vectr-ucla/direct_lidar_inertial_odometry)), it accelerates continuous-time IMU deskewing, voxel downsampling, KD-tree construction, neighborhood covariance estimation, and Generalized ICP (`NanoGICP`) scan-to-submap alignment across Intel® Core™ Ultra integrated GPUs, Intel® Arc™ discrete GPUs, and Intel® Core™ / Xeon® CPUs—while exposing a pure C++17 ABI and zero-PCL ROS 2 node that downstream applications can link with standard GCC.

---

## 1. Architectural Overview

`dlio-oneapi` separates the SYCL-compiled acceleration core (`dlio_core`) from a lightweight, standard-GCC ROS 2 wrapper (`dlio_ros2`) via a Pimpl shared-library boundary (`libdlio.so`).

```mermaid
flowchart TD
    subgraph AppLayer [Consuming Robotics AI Suite Application]
        ROS2[ROS 2 Navigation / Nav2 / Wandering]
        CppApp[Standalone C++17 Application]
    end

    subgraph WrapperLayer [Zero-PCL ROS 2 Wrapper - Standard GCC]
        Node[dlio_ros2 / DlioOdomNode]
        Conv[PointCloud2 Converter & IMU Lookahead]
    end

    subgraph CoreLayer [Pure C++17 Pimpl ABI - libdlio.so]
        Facade[dlio::Odometry API]
        OneAPI[OdomOneAPI & NanoGICPOneAPI]
        CPU[OdomCPU & NanoGICP Reference]
    end

    subgraph AccelLayer [Intel oneAPI & PCL Acceleration]
        PCL[libpcl-oneapi VoxelGrid & KdTreeFLANN]
        FLANN[libflann-oneapi GPU KD-Tree]
        SYCL[SYCL 2020 / Level Zero / oneDPL]
    end

    subgraph HWLayer [Target Compute Devices]
        iGPU[Intel Core Ultra Integrated GPU]
        dGPU[Intel Arc Discrete GPU]
        HostCPU[Intel Core / Xeon CPU Fallback]
    end

    ROS2 --> Node
    Node --> Conv
    Conv --> Facade
    CppApp --> Facade
    Facade --> OneAPI
    Facade --> CPU
    OneAPI --> PCL
    PCL --> FLANN
    OneAPI --> SYCL
    FLANN --> SYCL
    SYCL --> iGPU
    SYCL --> dGPU
    SYCL --> HostCPU
    CPU --> HostCPU
```

### Core Design Principles

<Grid columns="1 2 2 2">

<GridCard title="Pure C++17, PCL-Free, SYCL-Free Public ABI">

All SYCL 2020, `libpcl-oneapi`, `libflann-oneapi`, OpenMP, and Boost dependencies are encapsulated privately inside `libdlio.so`. Downstream C++17 and ROS 2 applications include only `<dlio/odometry.hpp>` and `<dlio/types.hpp>` and compile with standard GNU `g++`—no `icpx` or `-fsycl` flags required in consumer builds.

</GridCard>

<GridCard title="End-to-End Device-Resident Pipeline">

On Intel GPUs, continuous-time IMU deskewing, strided `pcl::oneapi::VoxelGrid` downsampling, `libflann-oneapi` Karras KD-tree construction, closed-form Cardano 3×3 covariance regularization, and lock-free work-group Gauss-Newton / Levenberg-Marquardt Hessian reductions chain directly on the SYCL queue with persistent Unified Shared Memory (USM) buffers and lazy host readbacks.

</GridCard>

<GridCard title="Runtime Backend Selection & CPU Fallback">

Applications choose between `auto`, `oneapi_gpu`, `oneapi_cpu`, and `cpu_openmp` at runtime via configuration or ROS 2 parameters without recompiling. When `allow_cpu_fallback` is enabled, `libdlio` automatically falls back to multi-threaded CPU OpenMP if no GPU device is present.

</GridCard>

<GridCard title="Zero-PCL ROS 2 Wrapper (`dlio_ros2`)">

Parses `sensor_msgs/msg/PointCloud2` in a single pass with zero `pcl_conversions` dependency, auto-detecting Ouster, Velodyne, Hesai, Livox, and generic XYZ layouts. Automatically resolves static TF2 extrinsics, synchronizes sweep-start scans with a non-blocking IMU lookahead buffer, and skips GPU-to-host readbacks when debug cloud topics have no subscribers.

</GridCard>

<GridCard title="Cold-Start GPU Warm-Up & Gap Resilience">

`OdomOneAPI` pre-warms its SYCL `VoxelGrid` and `NanoGICP` kernels once per GPU device during initialization before live sensor callbacks begin streaming, and guards IMU/observer time-step integration against multi-second sensor dropouts.

</GridCard>

<GridCard title="Tight Integration with `libpcl-oneapi` & `libflann-oneapi`">

Builds directly on the Intel® Robotics AI Suite [PCL oneAPI Component](../sensors/libpcl-oneapi.md) and [FLANN oneAPI Component](../sensors/libflann-oneapi.md) for GPU-resident voxel filtering and batched 3D KD-tree nearest-neighbor search.

</GridCard>

</Grid>

---

## 2. Packages and Libraries

`dlio-oneapi` is distributed as two modular packages:

| Package / Target | Build Type | Description |
| --- | --- | --- |
| `libdlio-oneapi` (`libdlio.so`, `dlio::dlio`, `dlio.pc`) | Pure CMake (`icpx`) | Shared C++17 odometry library installed under `/usr` with oneAPI SYCL GPU/CPU backends, OpenMP CPU reference backend, and optional header-only PCL adapter (`dlio/adapters/pcl.hpp`). |
| `ros-<distro>-dlio-ros2` (`dlio_odom_node`, `dlio_ros2_component`) | `ament_cmake` (`g++`) | Composable ROS 2 odometry node, zero-PCL `PointCloud2` converter, default parameter file (`dlio_params.yaml`), and launch file (`dlio.launch.py`). |

---

## 3. Package Installation & Setup

`dlio-oneapi` packages are distributed through the Intel® Robotics AI Suite APT package repositories.

### Supported Environments

- **Ubuntu 22.04 LTS (Jammy)** / ROS 2 Humble
- **Ubuntu 24.04 LTS (Noble)** / ROS 2 Jazzy
- **Ubuntu 26.04 LTS (Resolute)** / ROS 2 Lyrical
- **Intel® oneAPI DPC++/C++ Runtime & Toolkit**: 2026.1 or newer

### Installing Packages

<Tabs>
<TabItem value="ros-2-deployment-recommended" label="ROS 2 Deployment (Recommended)">

Install the ROS 2 node and runtime library (automatically pulls `libdlio-oneapi`, `libpcl-oneapi`, and `libflann-oneapi` runtime dependencies):

```bash
sudo apt-get update
sudo apt-get install -y ros-${ROS_DISTRO}-dlio-ros2
```

</TabItem>
<TabItem value="standalone-c-17-library" label="Standalone C++17 Library">

For standalone C++17 applications without ROS 2:

```bash
sudo apt-get update
sudo apt-get install -y libdlio-oneapi
```

</TabItem>
<TabItem value="building-from-source" label="Building from Source">

Building `dlio_core` from source requires Intel® oneAPI DPC++/C++ (`icpx`), `libpcl-oneapi-dev`, and `libflann-oneapi-dev`. Building `dlio_ros2` uses standard `g++`.

```bash
# 1. Source Intel oneAPI and ROS 2 environments
source /opt/intel/oneapi/setvars.sh
source /opt/ros/${ROS_DISTRO}/setup.bash

# 2. Build and test the pure C++17 core library + unit/ABI tests
make build
make test

# 3. Build both packages in a ROS 2 / Colcon workspace
make colcon-build
```

For CPU-only environments without the oneAPI toolkit, configure `src/dlio_core` with `-DDLIO_WITH_ONEAPI=OFF` using standard `g++`.

</TabItem>
</Tabs>

---

## 4. Consuming Application Integration Guide

### Option A: ROS 2 Integration (`dlio_ros2`)

#### Launch Example

```bash
ros2 launch dlio_ros2 dlio.launch.py \
  points_topic:=/points \
  imu_topic:=/imu \
  odom_topic:=/odom \
  backend:=auto \
  base_frame:=base_link \
  publish_tf:=true
```

#### Topics and Services

| Interface | Type | Direction | Description |
| --- | --- | --- | --- |
| `points` | `sensor_msgs/msg/PointCloud2` | Subscribed | Input 3D LiDAR point cloud (Ouster, Velodyne, Hesai, Livox, or generic XYZ). |
| `imu` | `sensor_msgs/msg/Imu` | Subscribed | Input 6-axis IMU stream (recommended 100–400 Hz). |
| `odom` | `nav_msgs/msg/Odometry` | Published | High-rate IMU-propagated and LiDAR-corrected 6-DoF odometry. |
| `tf` (`odom -> base_link`) | `tf2_msgs/msg/TFMessage` | Broadcast | Optional odometry transform (`publish_tf: true`). |
| `deskewed_points` | `sensor_msgs/msg/PointCloud2` | Published | Motion-corrected scan (lazy GPU readback only when subscribed). |
| `submap` | `sensor_msgs/msg/PointCloud2` | Published | Local keyframe submap (published only when subscribed). |
| `reset` | `std_srvs/srv/Trigger` | Service | Resets odometry pose, keyframes, submap, and IMU calibration state. |

#### Key ROS 2 Parameters (`config/dlio_params.yaml`)

| Parameter | Default | Description |
| --- | --- | --- |
| `backend` | `"auto"` | Compute backend: `"auto"`, `"oneapi_gpu"`, `"oneapi_cpu"`, or `"cpu_openmp"`. |
| `gpu_device_index` | `0` | GPU index when multiple Intel GPUs are present. |
| `allow_cpu_fallback` | `true` | Fall back to CPU OpenMP if the requested SYCL device is unavailable. |
| `num_threads` | `2` | Host CPU thread cap (recommended `2` when sharing CPU with Nav2 / perception). |
| `sensor_type` | `"auto"` | Point cloud layout: `"auto"`, `"ouster"`, `"velodyne"`, `"hesai"`, `"livox"`, or `"unknown"`. |
| `deskew` | `true` | Enable continuous-time per-point IMU motion deskewing (automatically disabled for `"unknown"`). |
| `enable_imu_lookahead` | `true` | Wait briefly for IMU samples covering the full sweep duration on sweep-start-stamped LiDARs. |
| `lookup_tf_extrinsics` | `true` | Automatically resolve `base_frame -> imu` and `base_frame -> lidar` static transforms via TF2. |
| `vf_res` | `0.25` | VoxelGrid leaf size in meters. |

### Option B: Pure C++17 Library Integration (`libdlio`)

:::tip
Because `libdlio.so` isolates all SYCL and PCL dependencies behind a Pimpl ABI, downstream C++17 and ROS 2 projects compile and link with standard GNU `g++`—no `icpx` or `-fsycl` compiler flags are required.
:::

#### Step 1: CMake Configuration

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_robot_odometry LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(dlio CONFIG REQUIRED)

add_executable(my_odom_app src/main.cpp)
target_link_libraries(my_odom_app PRIVATE dlio::dlio)
```

#### Step 2: C++17 Usage Example

```cpp
#include <dlio/odometry.hpp>
#include <iostream>
#include <vector>

int main()
{
  dlio::OdometryConfig cfg;
  cfg.backend = dlio::BackendType::Auto;  // Prefers Intel GPU, falls back to CPU
  cfg.num_threads = 2;
  cfg.vf_res = 0.25;
  cfg.deskew = true;

  dlio::Odometry odom(cfg);
  std::cout << "DLIO active device: " << odom.activeDeviceName() << std::endl;

  // Feed high-rate IMU samples
  dlio::ImuSample imu;
  imu.timestamp = 1.005;
  imu.linear_acceleration = {0.0f, 0.0f, 9.80665f};
  imu.angular_velocity = {0.0f, 0.0f, 0.0f};
  odom.processImu(imu);

  // Feed 3D LiDAR scans
  std::vector<dlio::LidarPoint> scan;
  // ... populate scan with {x, y, z, intensity, time_offset_s} ...
  dlio::FrameBreakdown fb = odom.processScan(1.100, scan, dlio::LidarSensorType::Ouster);

  if (fb.converged) {
    const dlio::OdometryState st = odom.state();
    std::cout << "Pose: [" << st.pose.position.x << ", "
              << st.pose.position.y << ", " << st.pose.position.z
              << "] (" << fb.total_ms << " ms)" << std::endl;
  }

  return 0;
}
```

#### Optional PCL Adapter

Applications already using PCL can include `<dlio/adapters/pcl.hpp>` (header-only) to convert between `pcl::PointCloud<T>` and `std::vector<dlio::LidarPoint>` without introducing PCL into `libdlio`'s public ABI.

---

## 5. Runtime Device Selection & Execution

In addition to `backend` and `gpu_device_index` in `OdometryConfig` or `dlio_params.yaml`, standard Intel® oneAPI environment variables control SYCL device visibility and kernel caching:

| Target / Setting | Runtime Variable Setting |
| --- | --- |
| **Intel Integrated or Arc Discrete GPU** | `export ONEAPI_DEVICE_SELECTOR=level_zero:gpu` |
| **Intel CPU (SYCL OpenCL)** | `export ONEAPI_DEVICE_SELECTOR=opencl:cpu` |
| **Persist Compiled GPU SPIR-V Kernels** | `export SYCL_CACHE_PERSISTENT=1` |

### Verification Command

Verify that the runtime discovers your Intel GPU compute device:

```bash
sycl-ls
```

Expected output includes an `ext_oneapi_level_zero:gpu` entry for your Intel integrated or Arc discrete GPU.

---

## 6. Performance Best Practices

<Grid columns="1 2 2 2">

<GridCard title="Enable Persistent SYCL Kernel Caching">

Set `SYCL_CACHE_PERSISTENT=1` in production robot deployments and containers. Although `OdomOneAPI::init()` pre-warms GPU kernels before live callbacks start, persistent caching eliminates cold SPIR-V JIT startup time on subsequent launches.

</GridCard>

<GridCard title="Keep Host CPU Threads Bounded (`num_threads: 2`)">

When co-scheduling DLIO alongside Nav2, ADBScan costmaps, and perception nodes, setting `num_threads: 2` keeps host CPU consumption low while GPU offload sustains high-rate 3D scan alignment.

</GridCard>

<GridCard title="Leverage Lazy Point Cloud Publishing">

Leave `/dlio/deskewed_points` and `/dlio/submap` unsubscribed in headless deployments. `dlio_odom_node` checks subscriber counts before requesting GPU-to-host readbacks, avoiding unnecessary device-to-host transfers.

</GridCard>

<GridCard title="Match IMU Lookahead to Your Sensor">

Keep `enable_imu_lookahead: true` for sweep-start-stamped rotating LiDARs (Ouster, Velodyne, Hesai). For instantaneous simulated clouds without per-point timestamps (e.g., Gazebo `gpu_lidar`), set `sensor_type: "unknown"`, `deskew: false`, and `enable_imu_lookahead: false`.

</GridCard>

</Grid>
