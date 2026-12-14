# Direct LiDAR-Inertial Odometry (DLIO) — Intel® oneAPI / SYCL Library & ROS 2 Package

This repository provides a reusable C++17 library (`libdlio`), a zero-PCL ROS 2 wrapper (`dlio_ros2`), and a deterministic benchmarking suite for **Direct LiDAR-Inertial Odometry (DLIO)** ([Chen et al., ICRA 2023](https://github.com/vectr-ucla/direct_lidar_inertial_odometry)) accelerated on Intel® CPUs and GPUs using Intel® oneAPI SYCL, `libpcl-oneapi`, and `libflann-oneapi`.

It supports runtime backend selection across single-thread CPU, multi-thread OpenMP CPU, SYCL OpenCL CPU, Intel® integrated GPUs, and Intel® Arc™ discrete GPUs:

1. **Reference CPU (`dlio_reference`)**: The original paper's `NanoGICP` + `nanoflann` + classical PCL pipeline (`OdomCPU`), configurable for single-threaded or OpenMP multi-threaded execution.
2. **Intel® oneAPI / SYCL (`dlio_oneapi`)**: A SYCL 2020 implementation (`OdomOneAPI` & `NanoGICPOneAPI`) pairing `pcl::oneapi::KdTreeFLANN` and `pcl::oneapi::VoxelGrid` with custom SYCL kernels for continuous-time IMU deskewing, closed-form Cardano 3×3 covariance eigen-regularization, Mahalanobis inverse calculation, and Gauss-Newton / Levenberg-Marquardt $6\times 6$ Hessian (`H, b`) reductions.

---

## Project Layout

- [docs/index.md](./docs/index.md): Component architecture, installation, ROS 2 & C++17 integration guide, runtime device selection, and performance best practices.
- [src/dlio_core/](./src/dlio_core/): Pure CMake C++17 shared library (`libdlio.so`, exported as `dlio::dlio` and `dlio.pc`) with a PCL-free, SYCL-free public ABI:
  - [include/dlio/types.hpp](./src/dlio_core/include/dlio/types.hpp) & [include/dlio/odometry.hpp](./src/dlio_core/include/dlio/odometry.hpp): Public C++17 API with runtime backend/device selection (`Auto`, `OneApiGpu`, `OneApiCpu`, `CpuOpenMP`) and CPU fallback.
  - [include/dlio/adapters/pcl.hpp](./src/dlio_core/include/dlio/adapters/pcl.hpp): Optional header-only PCL point cloud adapter.
  - [src/dlio/odom_cpu.cc](./src/dlio_core/src/dlio/odom_cpu.cc) & [src/nano_gicp/nano_gicp.cc](./src/dlio_core/src/nano_gicp/nano_gicp.cc): Reference CPU DLIO and `NanoGICP` + `nanoflann` implementation.
  - [src/dlio/oneapi/odom_oneapi.cc](./src/dlio_core/src/dlio/oneapi/odom_oneapi.cc) & [src/nano_gicp/oneapi/nano_gicp_oneapi.cc](./src/dlio_core/src/nano_gicp/oneapi/nano_gicp_oneapi.cc): Intel® oneAPI / SYCL accelerated DLIO and `NanoGICPOneAPI` implementation.
- [src/dlio_ros2/](./src/dlio_ros2/): Standard GCC `ament_cmake` ROS 2 package (zero `pcl_conversions` dependency) with a composable `DlioOdomNode` (`rclcpp_components`), zero-PCL `PointCloud2` converter (Ouster, Velodyne, Hesai, Livox, and generic XYZ layouts), static TF2 extrinsics lookup, sweep-start IMU lookahead, [config/dlio_params.yaml](./src/dlio_ros2/config/dlio_params.yaml), and [launch/dlio.launch.py](./src/dlio_ros2/launch/dlio.launch.py).
- [benchmarks/](./benchmarks/): Trajectory CLI runner ([dlio_runner.cc](./benchmarks/dlio_runner.cc)), real-world bag replay tool ([dlio_bag_replay.cc](./benchmarks/dlio_bag_replay.cc)), and Google Benchmark micro-benchmarks ([dlio_benchmarks.cc](./benchmarks/dlio_benchmarks.cc)).
- [scripts/](./scripts/): System power/thermal/latency profiler ([profile_system.py](./scripts/profile_system.py)), rosbag extractor/replay ([replay_rosbag.py](./scripts/replay_rosbag.py)), and real-bag power profiler ([profile_bag_power.py](./scripts/profile_bag_power.py)).
- [tests/](./tests/): GTest numerical parity (`test_dlio_parity`), C++17 library regression suite (`test_dlio_library`), PCL adapter tests (`test_dlio_pcl_adapter`), and automated pure-GCC ABI verification (`test_dlio_gcc_abi`).
- [CMakeLists.txt](./CMakeLists.txt), [CMakePresets.json](./CMakePresets.json), [Makefile](./Makefile): Top-level build, test, benchmark, and Debian packaging targets.

---

## Quickstart

### C++ Library, Tests, and Benchmarks

```bash
# Configure and build all libraries, tests, and benchmarks (requires Intel oneAPI icpx)
make build

# Run GTest parity, library, PCL adapter, and pure-GCC ABI test suites
make test

# Run the end-to-end trajectory comparison table (default: 16k pts/scan, 15 scans)
make run

# Run the multi-tier LiDAR ingestion sweep (16k -> 32k -> 64k -> 128k -> 256k pts/scan)
make sweep

# Run a CPU-budget-capped & core-pinned sweep (e.g., 2 host threads)
make sweep-capped THREADS=2

# Custom trajectory CLI options (point count, scan count, thread cap, core pinning, real-time 10 Hz pacing)
./build/dlio_runner --points 131072 --scans 40 --backend oneapi_gpu --max-threads 2 --pin-cores --pace-hz 10

# Run Google Benchmark micro-benchmarks
make benchmark
```

### ROS 2 Launch (`dlio_ros2`)

```bash
ros2 launch dlio_ros2 dlio.launch.py \
  points_topic:=/points \
  imu_topic:=/imu \
  odom_topic:=/odom \
  backend:=auto
```

---

## Architectural & Code-Level Optimizations in `dlio_oneapi`

Compared to the reference `NanoGICP` + `OdomCPU` implementation, `dlio_oneapi` introduces five targeted algorithmic and data-layout optimizations for SYCL devices:

1. **Analytic Cardano $3\times 3$ Eigensolver + Rank-1 Plane Projector ([src/dlio_core/src/nano_gicp/oneapi/nano_gicp_oneapi.cc](./src/dlio_core/src/nano_gicp/oneapi/nano_gicp_oneapi.cc))**:
   - Replaces per-point dynamic heap matrix allocations (`Eigen::Matrix<double, 4, -1>`) and iterative `Eigen::JacobiSVD<Eigen::Matrix3d>` with register-resident 6-float symmetric scatter accumulation and a branch-predictable **closed-form trigonometric Cardano cubic solver** (`computeRoots3Device`).
   - Exploits eigenvector orthogonality ($\mathbf{u}_1\mathbf{u}_1^T + \mathbf{u}_2\mathbf{u}_2^T + \mathbf{n}\mathbf{n}^T = \mathbf{I}$) under GICP `PLANE` regularization ($\lambda = (1, 1, \epsilon)$) to compute $\mathbf{C}_{\text{plane}} = \mathbf{I} - (1 - \epsilon)\mathbf{n}\mathbf{n}^T$ from **only the smallest eigenvector** $\mathbf{n}$ in 9 FMA ops, avoiding full 3-eigenvector extraction and $3\times 3$ matrix-matrix products.
2. **Zero-Copy Device-Resident KD-Tree Build & Async Batch $k$-NN (`libflann-oneapi` + `pcl::oneapi::KdTreeFLANN`)**:
   - Replaces scalar per-point `nanoflann` queries and host KD-tree builds with `libflann-oneapi`'s GPU-native Morton-sorted Karras KD-tree builder (`setInputCloud` from strided USM) and zero-copy `nearestKSearchAsync` writing directly into reusable `pcl::oneapi::DeviceArray<int>` / `DeviceArray<float>` USM buffers—chaining `transform → kNN → Mahalanobis → linearize` on the SYCL queue with zero host staging.
3. **Compact 9-Float ($36\text{ B}$) Covariance Layout + Closed-Form Cofactor Inverse**:
   - Compresses per-point covariances on device from `Eigen::Matrix4d` (`128 bytes/point` with zero-padded 4th row/col) to **9 contiguous FP32 values (`36 bytes/point`)**, cutting random gather memory bandwidth by **3.55×** during correspondence updates.
   - Replaces general $4\times 4$ FP64 matrix inversion with an inline, branchless $3\times 3$ symmetric cofactor/determinant inverse (`invert3x3Sym`) for the Mahalanobis term $(\mathbf{C}_B + \mathbf{R}\mathbf{C}_A\mathbf{R}^T)^{-1}$.
4. **Sparse Upper-Triangular $\mathbf{J}^T \mathbf{M} \mathbf{J}$ Expansion + Lock-Free Work-Group Reductions**:
   - Exploits the exact block sparsity of $\mathbf{J} = [\lfloor \mathbf{T}\mathbf{p}_A \rfloor_\times, -\mathbf{I}_3]$ and symmetry of $\mathbf{H}$ to evaluate only **21 upper-triangular entries of $\mathbf{H}$**, **6 entries of $\mathbf{b}$**, and **1 residual scalar** (`28` FP64 values total, preserving FP64 precision for solver conditioning while keeping geometry fetches in FP32).
   - Uses grid-strided `nd_range` kernels with `sycl::reduce_over_group` across ≤64 work-groups (zero global FP64 atomics), eliminating cache-line contention on `oneapi_cpu` and atomic stalls on GPUs.
   - Reuses persistent USM reduction/query/kNN buffers and caches stationary target submap USM uploads across frames via dirty-pointer tracking (`syncTargetDeviceBuffers`).
5. **Event-Chained SYCL Scan Deskewing & Strided GPU-Resident `VoxelGrid` ([src/dlio_core/src/dlio/oneapi/odom_oneapi.cc](./src/dlio_core/src/dlio/oneapi/odom_oneapi.cc))**:
   - Packs IMU-integrated intra-sweep $SE(3)$ poses into a reusable `12-float` (`3×4` affine) device lookup table for parallel per-point motion deskewing, chaining the returned `sycl::event` directly into `pcl::oneapi::VoxelGrid::filterAsync` over strided `dlio::Point` USM buffers without host `PointXYZ` repack copies.

---

## License & Attribution

- Original Intel-authored code in this repository (public C++17 library API/facade, `dlio_ros2`, benchmarks, scripts, tests, and CMake/CI packaging) is licensed under the **Apache License 2.0** — see [LICENSE](./LICENSE).
- This project builds upon and includes upstream open-source components whose original licenses and copyright notices are preserved in [THIRD_PARTY_NOTICES.md](./THIRD_PARTY_NOTICES.md):
  - **Direct LiDAR-Inertial Odometry (DLIO)** & **NanoGICP** — MIT License, VECTR Lab, UCLA (Kenny J. Chen, Ryan Nemiroff, Brett T. Lopez; ICRA 2023).
  - **fast_gicp** — BSD-3-Clause License (Kenji Koide).
  - **nanoflann** — BSD-2-Clause License (Marius Muja, David G. Lowe, Jose Luis Blanco).
