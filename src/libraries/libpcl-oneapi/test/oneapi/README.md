# PCL oneAPI Test Suite

This directory contains functional, unit, and integration tests for the **PCL oneAPI Extension** (`libpcl-oneapi`).

---

## Prerequisites

Host dependencies for running tests:
```bash
# Ubuntu / Debian
sudo apt update
sudo apt install -y libgtest-dev libboost-all-dev libtbb-dev
```

Ensure the Intel® oneAPI environment is initialized:
```bash
source /opt/intel/oneapi/setvars.sh
```

---

## Running Tests

### 1. Installed Extension Tests (`make test-installed`)
Tests the installed oneAPI extension components against installed upstream PCL and `flann-oneapi`:

```bash
# From repository root:
make test-installed
```

### 2. Release & Staged Consumer Tests (`make release-test`)
Builds and runs both the integrated PCL CTest suite and the isolated staged downstream consumer test suite:

```bash
# From repository root:
make release-test
```

The staged consumer suite (`test/oneapi/consumer/staged_filter`) validates that external CMake projects can consume `PCL-ONEAPI` components without manually specifying SYCL compiler or linker flags.

### 3. Device Selection for Testing
Control whether tests execute on Intel GPU or CPU fallback using `ONEAPI_DEVICE_SELECTOR`:

```bash
# Target Intel GPU (Level Zero):
ONEAPI_DEVICE_SELECTOR=level_zero:gpu make test-installed

# Target CPU fallback (OpenCL):
ONEAPI_DEVICE_SELECTOR=opencl:cpu make test-installed
```

---

## Test Organization

- `common/`: Memory management and USM allocation tests (`test_oneapi_common_memory`).
- `consumer/`: Downstream package integration and CMake discovery tests.
- `features/`: Normal estimation functional and edge-case parity tests.
- `filters/`: Spatial filters (`PassThrough`, `VoxelGrid`, `StatisticalOutlierRemoval`, `ExtractIndices`) and pipeline tests.
- `kdtree/`: KdTree search tests powered by `flann-oneapi`.
- `octree/`: Octree spatial structure and radius/KNN search tests.
- `registration/`: ICP and `SampleConsensusInitialAlignment` (SCIA) tests.
- `sample_consensus/`: RANSAC and plane consensus model tests.
- `search/`: Search wrapper tests against device KdTree.
- `segmentation/`: Device-accelerated consensus segmentation tests.
- `surface/` & `surface_omp/`: Moving Least Squares (MLS) and surface triangulation tests.

---

## Performance & Benchmarking

Performance benchmarking has migrated to Google Benchmark targets located under `benchmarks/oneapi/`. Benchmark targets are intentionally decoupled from functional CTest qualification. See [DEV_GUIDE.md](../../DEV_GUIDE.md) and [oneapi/README.md](../../oneapi/README.md) for benchmark instructions.



