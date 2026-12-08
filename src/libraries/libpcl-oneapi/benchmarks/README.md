# PCL oneAPI Performance & Benchmark Suite

This directory contains the comparative Google Benchmark suite for the **PCL oneAPI Extension** (`libpcl-oneapi`).

The suite evaluates three-way side-by-side performance across:
1. **Classical CPU**: Upstream Point Cloud Library baseline (single-thread and OpenMP multi-thread where available).
2. **oneAPI CPU Fallback**: Native SYCL execution targeted to CPU host cores via OpenCL.
3. **oneAPI GPU Acceleration**: Native SYCL execution on Intel® Arc™ discrete GPUs and integrated GPUs via Level Zero.

---

## 1. Benchmark Execution Modes & Timing Methodology

For each feature and algorithm, the suite distinguishes two primary operational regimes:

- **End-to-End (Host-Facing)**: Measures full pipeline execution from host input cloud to host output cloud, including PCIe host $\leftrightarrow$ device transfers, queue allocation, kernel dispatch, and host synchronization.
- **Device-Resident**: Measures pure kernel compute on pre-resident USM device allocations (`PointCloudDev`, `DeviceArray`, `DeviceArray2D`). Uses Google Benchmark's `UseManualTime()` with explicit `queue.wait()` synchronization barriers to isolate hardware kernel latency from driver runtime and host memory transfers.

All benchmarks track real-time hardware telemetry:
- **Throughput Rate**: Points per second (`points_per_sec`) or Queries per second (`queries_per_sec`) computed as iteration-invariant rates.
- **Thermal Sensors**: CPU package temperature (`cpu_temp_c`) from `coretemp` and GPU package temperature (`gpu_temp_c`) from the `xe` driver.
- **Energy & Power**: Average power consumption (`avg_power_w`) and cumulative energy (`total_energy_j`) via Intel RAPL when permitted by the environment.

---

## 2. Benchmark Machine Hardware Registry

### System Configuration 1 (Reference Workstation)
- **Date Tested**: 2026-09-09
- **Operating System**: Fedora Linux 44 (Kernel 6.x, x86_64)
- **Toolchain**: Intel® oneAPI Base Toolkit 2026.1 (`icpx` SYCL 2020, oneDPL, oneTBB)
- **CPU**: Intel® Core™ Ultra 9 285 (24 cores / 24 threads, up to 5.4 GHz, 36 MB L3 cache)
- **Discrete GPU (`oneapi_gpu`)**: Intel® Arc™ B580 Graphics (Battlemage G21, 12 GB VRAM, Level Zero v2 driver `1.15.38646+6`)
- **Integrated GPU (`oneapi_gpu_1`)**: Intel® Graphics 12.70.4 (Arrow Lake iGPU, Level Zero v2 driver `1.15.38646+6`)
- **Memory**: 64 GB DDR5

### System Configuration 0 (Historical DPCT Reference: Intel 11th Gen)
- **Processor**: 11th Gen Intel® Core™ i7-1185GRE @ 2.80 GHz
- **GPU**: Intel® Iris® Xe Graphics (96 EUs)
- **Software**: Older DPCT-based PCL oneAPI prototype (PCL 1.12 / 1.14 baseline)
- **Baseline Metric**: Octree processing of 192k points @ 10 Hz yielded **40 ms latency** (~1.92 Mpts/s).

---

## 3. Comparative Benchmark Results Matrix

### A. Octree (`octree`)
Dataset: $N = 121,438$ points ([test/oneapi/data/test_0.pcd](test/oneapi/data/test_0.pcd) / [test/oneapi/data/test_1.pcd](test/oneapi/data/test_1.pcd)).

| Configuration / Target | Radius Search ($r=1.0$) | Approx. Nearest Neighbor | $K$-NN Search ($k=6$) | Speedup vs. Historical Baseline (1.92 Mpts/s) |
| :--- | :---: | :---: | :---: | :---: |
| **Historical DPCT Baseline** (11th Gen iGPU) | ~40 ms (~1.92 Mpts/s) | — | — | 1.0× (Baseline) |
| **Classical CPU (Native PCL)** | 82.8 ms (1.47 Mpts/s) | 52.7 ms (2.44 Mpts/s) | 269 ms (452 kpts/s) | 0.76× (Radius) |
| **oneAPI CPU** (Core Ultra 9 285) | 36.2 ms (3.34 Mpts/s) | 4.36 ms (27.8 Mpts/s) | 157 ms (770 kpts/s) | 1.7× (Radius) / 14.5× (Approx) |
| **oneAPI GPU 1** (Arrow Lake iGPU) | **0.225 ms (538.5 Mpts/s)** | 6.78 ms (17.9 Mpts/s) | 408 ms (297 kpts/s) | **280× (Radius)** / 9.3× (Approx) |
| **oneAPI GPU** (Arc B580 dGPU) | **3.81 ms (31.8 Mpts/s)** | **0.370 ms (327.4 Mpts/s)** | 40.0 ms (3.03 Mpts/s) | **16.5× (Radius)** / **170× (Approx)** |

*Workload Projection for 192,000 Points @ 10 Hz (100 ms frame budget):*
- Historical DPCT iGPU: **40.0 ms** (40% of frame budget).
- Current Native SYCL on iGPU: **~0.35 ms** (< 0.5% of frame budget).
- Current Native SYCL on Arc B580 dGPU: **~6.0 ms** (6% of frame budget).

---

### B. KdTree Spatial Search (`kdtree`)
Dataset: $N_{\text{ref}} = 121,438$ points, $N_{\text{query}} = 4,096$ points.

| Configuration / Target | Radius Search ($r=1.0$) | $K$-NN Search ($k=32$) | Latency Reduction vs. Classical CPU |
| :--- | :---: | :---: | :---: |
| **Classical CPU (Native PCL)** | 2,342 ms (52.1 kqueries/s) | 175 ms (706 kqueries/s) | 1.0× (Baseline) |
| **oneAPI CPU** (Core Ultra 9 285) | 224 ms (540 kqueries/s) | 26.1 ms (4.64 Mqueries/s) | 10.5× (Radius) / 6.7× ($K$-NN) |
| **oneAPI GPU 1** (Arrow Lake iGPU) | 391 ms (310 kqueries/s) | 54.7 ms (2.21 Mqueries/s) | 6.0× (Radius) / 3.2× ($K$-NN) |
| **oneAPI GPU** (Arc B580 dGPU) | **143 ms (850 kqueries/s)** | **15.2 ms (7.99 Mqueries/s)** | **16.4× (Radius)** / **11.5× ($K$-NN)** |

---

### C. Normal Estimation (`features`)
Dataset: [test/cturtle.pcd](test/cturtle.pcd) ($N = 277,364$ points, $k = 32$).

| Configuration / Target | Execution Mode | Latency | Throughput | Speedup vs. 1-Thread CPU | Speedup vs. 24-Thread OpenMP |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Classical CPU (1 Thread)** | Host Compute | 713 ms | 339 kpts/s | 1.0× | 0.05× |
| **Classical OpenMP (24 Threads)** | Host Compute | 38.9 ms | 6.25 Mpts/s | 18.3× | 1.0× (Baseline) |
| **oneAPI CPU** (Core Ultra 9 285) | Device-Resident | 33.7 ms | 4.97 Mpts/s | 21.2× | 1.15× |
| **oneAPI GPU 1** (Arrow Lake iGPU) | Device-Resident | 77.9 ms | 2.15 Mpts/s | 9.2× | 0.50× |
| **oneAPI GPU** (Arc B580 dGPU) | End-to-End Host | 65.2 ms | 3.32 Mpts/s | 10.9× | 0.60× (includes PCIe) |
| **oneAPI GPU** (Arc B580 dGPU) | **Device-Resident** | **22.7 ms** | **7.38 Mpts/s** | **31.4×** | **1.71× faster than 24t OpenMP** |

---

### D. Spatial Filters (`filters`)
Dataset: [test/oneapi/data/using_kinfu_large_scale_output.pcd](test/oneapi/data/using_kinfu_large_scale_output.pcd), [test/oneapi/data/table_scene_lms400.pcd](test/oneapi/data/table_scene_lms400.pcd), [test/oneapi/data/cloud.pcd](test/oneapi/data/cloud.pcd).

| Filter Workload | Classical CPU | oneAPI CPU | oneAPI GPU 1 (iGPU) | oneAPI GPU (Arc B580) | Max Speedup |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Statistical Outlier Removal (SOR)** | 2,355 ms (422 kpts/s) | 227 ms (4.38 Mpts/s) | 778 ms (1.28 Mpts/s) | **205 ms (4.85 Mpts/s)** | **11.5× vs. CPU** |
| **VoxelGrid (Device-Resident)** | 13.0 ms (76.6 Mpts/s) | **6.30 ms (157.7 Mpts/s)** | 12.7 ms (78.4 Mpts/s) | 9.43 ms (105.4 Mpts/s) | **2.1× vs. CPU** |
| **PassThrough (Device-Resident)** | 1.92 ms (518 Mpts/s) | **1.20 ms (827 Mpts/s)** | 3.01 ms (330 Mpts/s) | 3.50 ms (284 Mpts/s) | **1.6× vs. CPU** |

---

### E. Surface Reconstruction: Moving Least Squares (`surface`)
Dataset: [test/oneapi/data/milk_color.pcd](test/oneapi/data/milk_color.pcd) ($N = 13,704$ points, polynomial order 2, search radius 0.1).

| Algorithm / Projection | Classical CPU | oneAPI CPU | oneAPI GPU 1 (iGPU) | oneAPI GPU (Arc B580) | Max Speedup |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **MLS Orthogonal** | 5,560 ms (2.47 kpts/s) | 987 ms (14.5 kpts/s) | 666 ms (20.6 kpts/s) | **399 ms (35.1 kpts/s)** | **13.9× vs. CPU** |
| **MLS Simple** | 6,276 ms (2.19 kpts/s) | 1,942 ms (7.30 kpts/s) | 1,065 ms (12.9 kpts/s) | **1,033 ms (13.7 kpts/s)** | **6.1× vs. CPU** |

---

### F. Point Cloud Registration: ICP (`registration`)
Dataset: [test/oneapi/data/test_P.pcd](test/oneapi/data/test_P.pcd) / [test/oneapi/data/test_Q.pcd](test/oneapi/data/test_Q.pcd) (20 iterations).

| Configuration / Target | End-to-End Latency | Throughput | Speedup vs. CPU | Notes |
| :--- | :---: | :---: | :---: | :--- |
| **Classical CPU** | 70.8 ms | 99.0 kpts/s | 1.0× (Baseline) | Single-core host iterative loop |
| **oneAPI GPU (Arc B580)** | 57.9 ms | 120.8 kpts/s | 1.22× | PCIe bus transfers on small iterations |
| **oneAPI GPU 1 (Arrow Lake iGPU)** | **24.8 ms** | **281.8 kpts/s** | **2.85×** | **Fastest**: Zero-copy shared system RAM |
| **oneAPI CPU** (Core Ultra 9 285) | 4,751 ms | 1.47 kpts/s | 0.015× | CPU driver synchronization loop overhead |

---

### G. Sample Consensus & Segmentation (`sample_consensus`, `segmentation`)
Dataset: [test/oneapi/data/test59.pcd](test/oneapi/data/test59.pcd) ($N = 307,200$ points).

| Algorithm | Classical CPU | oneAPI CPU | oneAPI GPU 1 (iGPU) | oneAPI GPU (Arc B580) |
| :--- | :---: | :---: | :---: | :---: |
| **Plane RANSAC (1,000 iters)** | 69.6 ms (4.42 Mpts/s) | 22.2 ms (13.8 Mpts/s) | **14.8 ms (20.8 Mpts/s)** | 100 ms (3.06 Mpts/s) |
| **SAC Plane Segmentation (50 iters)** | 13.2 ms (23.4 Mpts/s) | **6.01 ms (51.1 Mpts/s)** | 7.17 ms (42.9 Mpts/s) | 34.9 ms (8.81 Mpts/s) |

---

## 4. How to Run Benchmarks & Add a New Machine

### Quick Execution Commands
```sh
# Ensure oneAPI is initialized
source /opt/intel/oneapi/setvars.sh

# Run comparative benchmarks for any module (CPU vs GPU vs Classical)
make benchmark-module MODULE=kdtree
make benchmark-module MODULE=octree
make benchmark-module MODULE=features
make benchmark-module MODULE=filters
make benchmark-module MODULE=surface
make benchmark-module MODULE=registration

# Run specific device subsets
make benchmark-cpu MODULE=features   # Classical CPU vs OpenMP vs oneAPI CPU
make benchmark-gpu MODULE=features   # Classical CPU vs oneAPI GPU (dGPU & iGPU)

# Run full suite (all 42 targets)
make benchmark
```

### Procedure for Recording a New Machine
When running benchmarks on a new machine:
1. Record system details under **Section 2 (Hardware Registry)**:
   - CPU model, core count, frequency, and cache.
   - Discrete and integrated GPU models, EU count / Xe cores, VRAM, and driver version (via `sycl-ls --verbose`).
   - OS, kernel, and Intel® oneAPI Toolkit version.
2. Execute the suite and dump results to JSON:
   ```sh
   mkdir -p build/benchmarks
   ./build/oneapi-full-2026.1/benchmarks/benchmark_oneapi_octree \
     --benchmark_format=json > build/benchmarks/octree_<machine_id>.json
   ```
3. Add a new column or table in **Section 3** recording the new measurements.
