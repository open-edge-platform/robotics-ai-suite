# Release Notes: PCL oneAPI Robotics (v1.15.1-oneAPI)

## Overview

This release introduces native Intel oneAPI 2026.1 / SYCL 2020 acceleration for the Point Cloud Library (PCL), engineered specifically for high-throughput robotics perception, real-time 3D processing, and LiDAR/RGB-D point cloud pipelines.

Unlike previous experimental CUDA-bound or legacy DPCT-wrapped ports, this release delivers a production-grade, standalone extension architecture alongside full PCL integration. It eliminates all DPCT shims in favor of idiomatic SYCL 2020 constructs, supports external SYCL queue and Unified Shared Memory (USM) injection, pairs seamlessly with `libflann-oneapi`, and integrates directly with the Intel Autonomous Mobile Robotics (AMR) build and packaging ecosystem.

---

## What's New in 1.15.1+oneapi-5

* **`VoxelGrid` Min/Max & Sort Performance Optimization**:
  * Replaced the 6-way `sycl::reduction` in `VoxelGrid::filterStridedAsync` with a single-kernel work-group local-memory min/max reduction (≤64 groups), cutting min/max bounding-box latency by 5.5×–8×.
  * Packed `<voxel_key, point_index>` into a single `DeviceArray<sycl::int2>` sorted with `oneDPL` `std::sort` on GPU (eliminating 32-bit radix `sort_by_key` kernel-launch overhead) and `tbb::parallel_sort` on CPU devices, while preserving 100% GPU-resident `DEVICE_MEMORY` and `filterAsync` event chaining.
  * Delivers **1.44×–1.90×** speedup on Intel iGPU (`256k` at `1.30 ms` / `202 Mpts/s`) and **1.60×–2.06×** speedup on OpenCL CPU.
* **Debian Trixie & Fedora 44/45 Multi-Distro Packaging**:
  * Added CPack RPM packaging, `lib64` library install/discovery support, declarative RPM build-dependency generation, and CI/CD workflows for Debian Trixie (`trixie`), Fedora 44 (`f44`), and Fedora 45 (`f45`).
* **Build-Time Optimization**:
  * Added `per_source` SYCL device code splitting, `-gline-tables-only`, and Ninja job pools for faster oneAPI builds.

---

## What's New in 1.15.1+oneapi-4

* **Zero-Copy Device-Resident `KdTreeFLANN` & On-Queue Transforms**:
  * Added `KdTreeFLANN::nearestKSearch` overloads accepting caller-owned USM pointers (`const float* d_queries`, with optional byte stride), reusable `DeviceArray<int>` / `DeviceArray<float>` outputs (no reallocation when already sized), and `PointCloudDevConstPtr` directly without host TBB staging.
  * Added a device-native `setInputCloud` fast path for `PointCloudDev` and raw strided USM buffers, leveraging `libflann-oneapi`'s GPU Karras-Morton KD-tree builder (`1.9.2-5+`) with zero host staging.
  * Added header-only SYCL `pcl::oneapi::transformPointCloud` helpers (`pcl/oneapi/common/transforms.h`) for transforming `PointCloudDev` directly into caller-owned USM float buffers or another `PointCloudDev` on a `sycl::queue`.
* **Asynchronous `sycl::event` Chaining Across Modules**:
  * Added optional `const std::vector<sycl::event>& deps = {}` dependency chaining to `transformPointCloud`, `KdTreeFLANN::nearestKSearchAsync`, `PassThrough::filterAsync`, and `VoxelGrid::filterAsync`.
  * Eliminates intermediate host-synchronization bubbles in iterative registration loops (`transformPointCloud → nearestKSearchAsync → downstream reduction`, saving 22% on Intel iGPU and 40% on Arc B580 across 20 LM iterations) and per-scan filter pipelines (`PassThrough::filterAsync → VoxelGrid::filterAsync → transformPointCloud`, 1.90× faster than sync on Intel iGPU).
* **GPU-Resident `VoxelGrid` Pipeline**:
  * Replaced `VoxelGrid`'s serial host min/max and run-length loops with a 100% GPU-resident `DEVICE_MEMORY` pipeline (`sycl::reduction` min/max, `oneapi::dpl::sort_by_key` radix sort, and parallel GPU range compaction) backed by reusable member scratch buffers.
* **Custom Robotics Point Struct Support**:
  * Added stride-aware USM overloads to `KdTreeFLANN::setInputCloud` and `VoxelGrid::filter` / `filterAsync` so precompiled `PointXYZ` libraries can ingest custom 16-byte-aligned point structs (with intensity, timestamps, ring IDs, etc.) directly without point-type conversions.
  * Installed `pcl/oneapi/impl/pcl_base.hpp` and `pcl/oneapi/common/impl/*.hpp` so `PCL_NO_PRECOMPILE` header-only custom point instantiations work from installed packages.

---

## Architectural Highlights

### 1. Dual Build Architectures: Standalone Extension vs. Full PCL
* **Standalone Extension (`PCL_ONEAPI_EXTENSION_ONLY=ON`)**:
  Builds and installs only the accelerated oneAPI modules against an existing, upstream system PCL installation (`find_package(PCL REQUIRED)`). Applications link against their system PCL and consume oneAPI acceleration add-on libraries without recompiling upstream PCL.
* **Full PCL Integrated Build (`BUILD_ONEAPI=ON`)**:
  Builds the entire PCL 1.15.1 distribution with all core, oneAPI, tools, apps, and benchmark targets unified under Intel oneAPI `icpx` / `icx`.

### 2. Complete Elimination of DPCT Legacy Shims
* Eliminates all legacy Intel DPC++ Compatibility Tool (DPCT) runtime dependencies (`dpct/dpct.hpp`, `dpct/dpl_utils.hpp`), macros (`__dpct_inline__`, `__dpct_align__`), and custom CUDA helper headers (`cutil_math.h`).
* Replaces legacy calls with standard SYCL 2020 constructs (`sycl::queue`, `sycl::nd_item`, `sycl::sub_group`, `sycl::atomic_ref`, `sycl::local_accessor`) and direct oneDPL algorithms (`oneapi::dpl::sort`, `oneapi::dpl::iota`).

### 3. Queue Injection and USM Buffer Adoption Contract
* Accelerated classes support user-injected `sycl::queue` instances via `setQueue()`, allowing perception pipelines to run on dedicated Level Zero GPU sub-devices, custom in-order queues, or CPU fallback queues:
  ```cpp
  sycl::queue custom_queue(sycl::gpu_selector_v, sycl::property::queue::in_order{});
  pcl::oneapi::PassThrough<PointT> filter;
  filter.setQueue(custom_queue);
  ```
* Provides zero-copy Unified Shared Memory (USM) adoption patterns across perception algorithms, preventing per-frame host-device synchronization bottlenecks in continuous sensor loops.

### 4. Integration with `libflann-oneapi`
* Seamlessly binds to `libflann-oneapi` (v1.9.2-oneAPI) for GPU-accelerated 3D KD-Tree nearest neighbor queries across search, filters, features, registration, and surface modules.
* Discovers and configures `flann-oneapi` via CMake package targets (`flann_oneapi::flann_oneapi`).

---

## Accelerated Modules

| Module | Features & Capabilities |
| :--- | :--- |
| **`pcl_oneapi_common`** | SYCL device runtime manager, `sycl_queue.h`, memory allocation utilities, and core data abstractions. |
| **`pcl_oneapi_kdtree`** | GPU-accelerated 3D KD-Tree nearest neighbor and radius search powered by `libflann-oneapi`. |
| **`pcl_oneapi_search`** | Generic search interfaces and KD-Tree search backend integration. |
| **`pcl_oneapi_octree`** | Hierarchical spatial octree construction, radius search, kNN search, and change detection. |
| **`pcl_oneapi_features`** | Point feature representations, surface normal estimation with sub-group reduction kernels. |
| **`pcl_oneapi_filters`** | PassThrough, VoxelGrid, StatisticalOutlierRemoval (SOR), and ExtractIndices filtering. |
| **`pcl_oneapi_registration`** | Iterative Closest Point (ICP), Sample Consensus Initial Alignment (SAC-IA), and correspondence estimation. |
| **`pcl_oneapi_sample_consensus`** | Parallel RANSAC and M-estimator sample consensus plane, sphere, and line model fitting. |
| **`pcl_oneapi_segmentation`** | SAC segmentation algorithms and Euclidean cluster extraction. |
| **`pcl_oneapi_surface` / `_omp`** | Moving Least Squares (MLS) surface smoothing and Greedy Projection Triangulation mesh reconstruction. |

---

## Benchmarking and Validation Suite

### 1. Tri-Target Comparative Performance Harness
A unified Google Benchmark harness (`benchmarks/`) allows head-to-head performance comparison across three execution models on identical point cloud inputs:
1. **Classical CPU** (Baseline sequential PCL implementation)
2. **Classical OpenMP** (Multi-threaded CPU PCL implementation)
3. **oneAPI SYCL** (Level Zero GPU or oneAPI CPU implementation)

Convenience Makefile targets:
```sh
make benchmark-module MODULE=kdtree
make benchmark-cpu MODULE=filters
make benchmark-gpu MODULE=features
```

### 2. Comprehensive Test Infrastructure
* **Modular CTest Suites**: Covers functional correctness, boundary edge cases, floating-point tolerances, and queue lifecycle safety across all modules.
* **Staged Consumer Validation**: Validates external consumption against installed artifact prefixes using `test/oneapi/consumer/staged_filter`.
* **Bounded Fuzz Testing**: LibFuzzer executables (`oneapi_fuzzer_*`) for KD-Tree, filters, octree, segmentation, sample consensus, and surface modules.

---

## Packaging

* **Debian CPack Integration**: Produces standard multi-component Debian packages (`libpcl-oneapi-common1.15`, `libpcl-oneapi-kdtree1.15`, etc.) with automatic runtime dependencies (`PACKAGE_VERSION_SUFFIX`).
* **Decoupled Development Packages**:
  * `libpcl-dev`: Upstream PCL headers (`/usr/include/pcl-1.15/pcl/*`), standard unversioned `.so` symlinks, pkg-config files, and `PCLConfig.cmake`.
  * `libpcl-oneapi-dev`: Intel oneAPI acceleration headers (`/usr/include/pcl-1.15/pcl/oneapi/*`), accelerated `.so` symlinks, oneAPI pkg-config files, and `PCL-ONEAPIConfig.cmake`. Depends on `libpcl-dev` and `libflann-oneapi-dev`.
* **Debian Build-Depends Generator**: `cmake/GenerateDebianBuildDepends.cmake` synthesizes package dependencies verified via `mk-build-deps` and `dpkg-checkbuilddeps`.

---

## Migration Example

### Downstream `CMakeLists.txt`
```cmake
cmake_minimum_required(VERSION 3.25)
project(my_robotics_pipeline LANGUAGES CXX)

# Find upstream PCL and oneAPI acceleration extension
find_package(PCL CONFIG REQUIRED COMPONENTS common filters)
find_package(PCL-ONEAPI CONFIG REQUIRED COMPONENTS oneapi_common oneapi_filters)

add_executable(pointcloud_filter main.cpp)
target_compile_features(pointcloud_filter PRIVATE cxx_std_17)
target_compile_options(pointcloud_filter PRIVATE -fsycl -fsycl-unnamed-lambda)
target_link_options(pointcloud_filter PRIVATE -fsycl)

target_link_libraries(pointcloud_filter PRIVATE
    pcl_common
    pcl_oneapi_common
    pcl_oneapi_filters
)
```

### Downstream C++ Application
```cpp
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <sycl/sycl.hpp>

int main()
{
    // Configure SYCL execution queue (e.g. Level Zero GPU)
    sycl::queue q(sycl::gpu_selector_v, sycl::property::queue::in_order{});

    auto cloud = std::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
    // ... populate cloud ...

    // Execute accelerated PassThrough filter with custom queue
    pcl::oneapi::PassThrough<pcl::PointXYZ> pass;
    pass.setQueue(q);
    pass.setInputCloud(cloud);
    pass.setFilterFieldName("z");
    pass.setFilterLimits(0.0f, 1.5f);

    auto filtered = std::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
    pass.filter(*filtered);

    return 0;
}
```
