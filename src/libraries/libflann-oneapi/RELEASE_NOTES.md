# Release Notes: FLANN oneAPI Robotics

## v1.9.2-5 (Fused GPU kNN & Resident Radius Search)

### Highlights
* **Fused `nearestKernel` Validation & Index Remapping**:
  * Pre-allocated a reusable 4-byte `HOST_MEMORY` (`sycl::malloc_host`) validity flag on `GpuHelper` (guarded for `const`-method thread safety), eliminating per-call `sycl::malloc_device` / `sycl::free`, `fill()`, `memcpy()`, and intermediate host `.wait()`s in `knnSearchGpu(..., matrices_in_gpu_ram = true)` and `radiusSearchGpuResidentImpl`.
  * Fused `gpu_vind_` remapping and `isfinite(q)` checks directly into `nearestKernel`, reducing GPU-resident `knnSearchGpu` from 5 host waits and 3 kernels down to 1 kernel and 1 wait, and fixing strided output remapping when `indices.stride > knn * sizeof(int)`.
* **Host-Path kNN Staging Optimization**: Switched host-matrix `knnSearchGpu` staging buffers to `DEVICE_MEMORY` with chained async events (2.06×–3.46× faster on small-to-medium host kNN batches on Intel Arc B580).

> **Note:** All measured performance differences reported above come from artificial benchmarks (`flann_oneapi_benchmark`) on specific test hardware; real-world performance will vary depending on system configuration, GPU/memory architecture, point-cloud distribution, and workload.

---

## v1.9.2-4 (Device-Native KD-Tree Construction)

### Highlights
* **100% Device-Native KD-Tree Construction (SYCL + oneDPL)**: Replaced the host-CPU TBB builder in `KDTreeOneAPI3dIndex::buildIndex()` with a fully device-resident isotropic 63-bit Morton-sorted collapsed Karras binary radix tree built via SYCL kernels and `oneapi::dpl::sort_by_key`.
  * **11.8×–18.0× faster index builds** at 10K–1M points on Intel Arc B580 (100K build drops from 15.8 ms to 1.34 ms; 1M build drops from 99.5 ms to 5.54 ms).
  * **14.7× faster single-reuse build+search cycles** at 100K points (24.4 ms to 1.66 ms).
* **Device-Resident Tree Buffers (`DEVICE_MEMORY`) & Zero-Copy `malloc_device` Inputs**:
  * Internal tree buffers (`splits`, `children`, `parent`, `aabb_min`, `aabb_max`, `points`, `vind`) now reside in `sycl::malloc_device` memory, eliminating USM shared-memory page-migration latency on discrete GPUs.
  * `input_is_gpu_float4 = true` now inspects pointer residency via `sycl::get_pointer_type()` and consumes `sycl::malloc_device` / `sycl::malloc_shared` point clouds zero-copy with device-side finiteness validation (no host dereference).
  * `radiusSearchGpu()` now remaps output indices on device via `par_indices` instead of host TBB loops.
* **Thread Safety & Hygiene**: Eliminated legacy static mutable builder globals and fixed an `offset_to_global` allocation leak in `DeviceKdTreeBuilder`.
* **Known Tradeoff (Long-Lived / Large-Radius Searches)**: Across multiple silicon SKUs, benchmarks show a slight slowdown (e.g., ~9% on middle-range LiDAR radius search) for long-pole / high-neighbor-count radius searches repeatedly executed against the same static index, where Morton-radix splits can visit slightly more nodes than the legacy host midpoint KD-tree. Workloads with frequent index rebuilds or kNN / small-radius queries see substantial net speedups.

> **Note:** All measured performance differences reported above come from artificial benchmarks (`flann_oneapi_benchmark`) on specific test hardware; real-world performance will vary depending on system configuration, GPU/memory architecture, point-cloud distribution, and workload.

---

## v1.9.2-oneAPI (Initial Release)

### Overview

This release introduces native Intel oneAPI 2026.1 / SYCL acceleration for 3D KD-Tree search in FLANN, engineered specifically for high-throughput robotics, point-cloud, and LiDAR processing pipelines.

Unlike previous monolithic or CUDA-bound implementations, this version delivers a standalone add-on library (`libflann_oneapi`) that coexists seamlessly with upstream/system CPU FLANN installations (such as `flann::flann_cpp` in PCL).

---

## Breaking Changes and Migration Guide

### 1. Library and CMake Export Renaming
* **Target Names**: CMake exported targets have been renamed to avoid namespace collisions and reflect oneAPI standardization:
  * **Shared target**: `flann_oneapi::flann_oneapi` (previously `flann::flann_dp` / `flann_cuda`)
  * **Static target**: `flann_oneapi::flann_oneapi_static` (previously `flann::flann_dp_s` / `flann_cuda_s`)
* **Package Discovery**: Use `find_package(FlannOneAPI CONFIG REQUIRED)` or find via the dedicated package directory `<prefix>/lib/cmake/flann-oneapi/FlannOneAPIConfig.cmake`.
* **Binary Artifacts**:
  * Shared library: `libflann_oneapi.so` (SONAME `libflann_oneapi.so.1.9`)
  * Static library: `libflann_oneapi_static.a` (installed with output name `libflann_oneapi.a`)
* **pkg-config**: The pkg-config file is now [src/cpp/flann/algorithms/dpcpp/flann-oneapi.pc.in](src/cpp/flann/algorithms/dpcpp/flann-oneapi.pc.in) (`pkg-config --libs flann-oneapi`).

### 2. Header Include Path Relocation
* Headers are isolated under `include/flann-oneapi/flann/algorithms/dpcpp/` to prevent overwriting base FLANN distribution headers.
* Consumers consuming exported targets will automatically receive the updated interface include directories:
  ```cpp
  #include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
  #include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index_params.h>
  ```

### 3. Algorithm Identifier and Class Aliases
* **Algorithm Enum**: Standardized to `flann::FLANN_INDEX_KDTREE_ONEAPI` (`8`). `FLANN_INDEX_KDTREE_DPCPP` is retained as a compatibility alias in [src/cpp/flann/defines.h](src/cpp/flann/defines.h#L88-L90).
* **Class Names**:
  * Recommended: `flann::KDTreeOneAPI3dIndex<Distance>` and `flann::KDTreeOneAPI3dIndexParams`
  * Backward compatibility alias: `flann::KDTreeDpcpp3dIndex<Distance>` and `flann::KDTreeDpcpp3dIndexParams`

### 4. Toolchain and C++ Standard Baseline
* **C++ Standard**: C++17 is now strictly required (`cxx_std_17`).
* **Toolchain**: Requires Intel oneAPI DPC++/C++ Compiler 2026.1+ (`icpx -fsycl`).
* **Dependencies**: Direct dependencies on `oneDPL` and Intel `TBB` (`TBB::tbb`).
* **DPCT Removal**: Legacy DPCT (Intel DPC++ Compatibility Tool) runtime headers and CUDA utility shims (`cutil_math.h`, `gpu_memory_manager`) have been eliminated in favor of idiomatic SYCL 2020 constructs.

### 5. Stricter Invariant and Error Handling Contracts
* `buildIndex()` throws `flann::FLANNException` if the input dataset is empty or contains non-finite (`NaN`/`Inf`) values.
* Query matrices and radius parameters are strictly validated: non-finite coordinates or negative radii throw `flann::FLANNException`.
* Unsupported operations on device indexes (`clone()`, `saveIndex()`, `loadIndex()`, `removePoint()`) throw explicit exceptions rather than failing silently or causing undefined behavior.
* Index dimensionality is strictly constrained to 3D point clouds (`dim == 3`).

---

## Key Features and Enhancements

### 1. High-Performance Native SYCL 3D KD-Tree
* Pure SYCL 2020 kernel implementation targeting Intel GPUs via Level Zero / oneAPI Unified Runtime and Intel CPUs.
* Significant GPU throughput acceleration on large batch queries ($>16\text{K}$ to $64\text{K}$ points) and continuous streaming frame workloads.

### 2. Resident Radius Search (`radiusSearchResident`)
Designed for zero-allocation, tight-loop robotics and perception pipelines (e.g., Euclidean clustering, DBSCAN, normal estimation):
* **Persistent USM Buffers**: Reuses caller-owned Unified Shared Memory (USM) device memory across iterations, eliminating per-frame host/device allocation and materialization overhead.
* **Per-Query Radii**: Supports uniform radius queries or heterogeneous per-query radii arrays in a single kernel dispatch.
* **Direct Remapping**: Performs dataset index remapping directly on device and outputs contiguous, fixed-stride neighborhood results with valid neighbor counts.

### 3. External Queue Lifecycle Management
* New overloaded constructor accepts caller-provided `sycl::queue` instances:
  ```cpp
  flann::KDTreeOneAPI3dIndex<flann::L2<float>> index(dataset, my_queue, params);
  ```
* Grants consumers fine-grained control over device selection (e.g., dedicated Level Zero GPU sub-devices), SYCL execution contexts, profiling properties, and asynchronous error handlers.

### 4. Standalone Coexistence Packaging
* Native packaging tooling for Ubuntu (DEB), Fedora (RPM), and generic TGZ artifacts.
* Packaged runtime and development files do not conflict with distribution-provided stock `libflann-dev` / `flann-devel` packages, allowing unified CPU and GPU pipeline execution in the same application binary.

### 5. Verification, Fuzzing, and Benchmark Suites
* **Unit Testing**: Modular GoogleTest suite covering invariants, kNN search, radius search, resident search, memory layouts, and queue lifecycles.
* **Fuzz Testing**: Bounded `libFuzzer` target ([test/fuzzertest_dp.cpp](test/fuzzertest_dp.cpp)) with structured and contract validation test corpora.
* **Workload Benchmarks**: Micro- and macro-benchmarks measuring build time, kNN, radius, stream frames, index reuse, real-world point clouds (`cloud.h5`), soak stability, and DBSCAN pipeline telemetry.
* **Consumer Integration Fixture**: [dev/oneapi-consumer/main.cpp](dev/oneapi-consumer/main.cpp) validating both shared and static library linkage against external installs.

---

## Migration Example: Downstream CMake

### Updating `CMakeLists.txt`
```cmake
# Before (Legacy)
find_package(Flann REQUIRED)
target_link_libraries(my_robotics_app PRIVATE flann::flann_dp)

# After (FLANN oneAPI Standalone)
find_package(flann CONFIG REQUIRED)          # Upstream CPU FLANN (if needed)
find_package(FlannOneAPI CONFIG REQUIRED)     # oneAPI Acceleration Add-on

target_link_libraries(my_robotics_app
    PRIVATE
        flann::flann_cpp                      # Stock FLANN
        flann_oneapi::flann_oneapi            # oneAPI Accelerated Index
)
```

### Updating C++ Search Code
```cpp
#include <flann/flann.hpp>
#include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
#include <sycl/sycl.hpp>

// Create explicit SYCL queue on Level Zero GPU
sycl::queue q(sycl::gpu_selector_v, sycl::property::queue::in_order{});

// Initialize oneAPI 3D KD-Tree Index
flann::KDTreeOneAPI3dIndexParams params(/*leaf_max_size=*/64);
flann::KDTreeOneAPI3dIndex<flann::L2<float>> gpu_index(dataset_matrix, q, params);
gpu_index.buildIndex();

// Execute search
gpu_index.knnSearch(queries_matrix, indices_matrix, dists_matrix, k, search_params);
```
