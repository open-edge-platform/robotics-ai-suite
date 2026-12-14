# PCL oneAPI Extension (`libpcl-oneapi`)

The **PCL oneAPI Extension** provides high-performance, native SYCL and oneDPL accelerated point cloud processing algorithms under the `pcl::oneapi` namespace. It runs across Intel® Arc™ GPUs, Intel® Data Center GPUs, and OpenCL/SYCL CPU devices.

The extension is designed as an adapter layer on top of upstream Point Cloud Library (PCL 1.15.1+) and pairs with [`flann-oneapi`](https://github.com/open-edge-platform/robotics-ai-suite/tree/main/src/libraries/libflann-oneapi) for accelerated spatial neighbor searches.

---

## Supported Accelerated Modules

| Module | Accelerated Algorithms / Features | Backend & Acceleration |
| :--- | :--- | :--- |
| **`oneapi/common`** | `sycl_queue.h`, `PointCloudDev<T>`, `DeviceArray<T>`, centroids | Native SYCL queue abstraction, USM & buffer management |
| **`oneapi/kdtree` & `search`** | `KdTreeFLANN`, `search::KdTree` | Parallel tree search powered by `flann-oneapi` |
| **`oneapi/octree`** | Radius, nearest-neighbor, and K-nearest-neighbor search | Native SYCL octree traversal |
| **`oneapi/filters`** | `PassThrough`, `VoxelGrid`, `StatisticalOutlierRemoval`, `ExtractIndices` | Parallel reduction, sorting, and spatial filtering via oneDPL |
| **`oneapi/features`** | `NormalEstimation`, `NormalEstimationOMP` | Vectorized covariance matrix eigen-decomposition |
| **`oneapi/sample_consensus`** | RANSAC, plane/cylinder model estimation | Parallel consensus evaluation |
| **`oneapi/segmentation`** | `SACSegmentation` | Device-accelerated consensus segmentation |
| **`oneapi/registration`** | ICP and SampleConsensusInitialAlignment | Device-accelerated point-cloud registration |
| **`oneapi/surface`** | `MovingLeastSquares`, `ConvexHull` | SYCL surface reconstruction |
| **`oneapi/utils`** | Segmented sort, repacks, device reductions | Core device utility kernels (oneDPL native) |

---

## Prerequisites

### 1. System Dependencies
Install host build dependencies:

```sh
# Debian or Ubuntu
sudo apt update && sudo apt install -y cmake ninja-build g++ gfortran libflann-dev libeigen3-dev libtbb-dev libgtest-dev libbenchmark-dev lld

# Fedora
sudo dnf install cmake ninja-build flann-devel eigen3-devel tbb-devel gtest-devel google-benchmark-devel lld
```

### 2. Intel® oneAPI Base Toolkit
The supported Linux toolchain is Intel® oneAPI 2026.1+ installed under `/opt/intel/oneapi`.

### 3. Environment Setup
Configure the environment variables pointing to `flann-oneapi` and your upstream PCL installation:

```sh
source /opt/intel/oneapi/setvars.sh

export FLANN_ONEAPI_SOURCE_DIR=/path/to/flann-oneapi-robotics
export FLANN_ONEAPI_PREFIX="$FLANN_ONEAPI_SOURCE_DIR/build/install"

# Optional when a compatible system PCL is installed:
export PCL_PREFIX=/path/to/upstream-pcl/install
```

`PCL_PREFIX` is optional when a compatible system PCL is installed. When set, it must contain upstream PCL's `share/pcl-*/PCLConfig.cmake` and is used instead of system PCL.

---

## Build and Install

### Option A: Standalone Extension (Recommended)
Builds and installs only the oneAPI adapter libraries against an existing upstream PCL install.

```sh
# 1. Build and install paired FLANN extension
make -C "$FLANN_ONEAPI_SOURCE_DIR" install

# 2. Build and install libpcl-oneapi
source /opt/intel/oneapi/setvars.sh
cmake --preset oneapi-2026.1
cmake --build --preset oneapi-2026.1
cmake --install build/oneapi-extension-2026.1
```

From the repository root, `make` / `make standalone` and `make standalone-install` run this extension-only workflow.

### Option B: Full Monolithic Build
`make full` / `make full-install` are available when a combined classical PCL and oneAPI build is needed; this uses the root CMake preset and retains the full-library build cost.

---

## Selecting SYCL Devices

The active device backend is controlled at runtime via standard oneAPI environment variables:

```sh
# Run on Intel GPU via Level Zero:
export ONEAPI_DEVICE_SELECTOR="level_zero:gpu"

# Fallback to CPU via OpenCL:
export ONEAPI_DEVICE_SELECTOR="opencl:cpu"
```

---

## Running Tests & Parity Validation

Tests verify functional correctness and numerical parity against classical CPU / OpenMP implementations.

```sh
# Build and run installed-extension tests:
make test-installed
```

Individual test executables can also be run directly:
```sh
export ONEAPI_DEVICE_SELECTOR="level_zero:gpu"
./build/oneapi-tests-2026.1/test_oneapi_passthrough
./build/oneapi-tests-2026.1/test_oneapi_kdtree
```

---

## Running Benchmarks

The repository includes a comprehensive Google Benchmark suite under `benchmarks/` to measure speedups across Classical CPU, OpenMP, oneAPI CPU, and oneAPI discrete and integrated GPUs. See [benchmarks/README.md](../benchmarks/README.md) for full benchmark results, machine registry, and methodology.

### Executing Benchmarks
```sh
# Run comparative benchmarks for any module (Classical vs. oneAPI CPU vs. oneAPI GPU)
make benchmark-module MODULE=kdtree
make benchmark-module MODULE=octree
make benchmark-module MODULE=features
make benchmark-module MODULE=filters

# Run specific device subsets
make benchmark-cpu MODULE=features   # Classical CPU vs. OpenMP vs. oneAPI CPU
make benchmark-gpu MODULE=features   # Classical CPU vs. oneAPI GPU (dGPU & iGPU)

# Run entire suite (all targets)
make benchmark
```

---

## Downstream Project Integration

The extension package is named `PCL-ONEAPI`. Downstream projects locate it with `find_package(PCL-ONEAPI CONFIG REQUIRED)` after making the PCL and oneAPI extension prefixes available to CMake.

### CMake Configuration
```cmake
cmake_minimum_required(VERSION 3.25)
project(my_pointcloud_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)

find_package(PCL CONFIG REQUIRED COMPONENTS common io)
find_package(PCL-ONEAPI CONFIG REQUIRED COMPONENTS oneapi_common oneapi_filters oneapi_features)

add_executable(my_app main.cpp)

target_compile_options(my_app PRIVATE -fsycl -fsycl-unnamed-lambda)
target_link_options(my_app PRIVATE -fsycl)

target_link_libraries(my_app PRIVATE
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES}
)
```

### Example Usage (`main.cpp`)
```cpp
#include <pcl/io/pcd_io.h>
#include <pcl/point_types.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <iostream>

int main(int argc, char** argv) {
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  if (pcl::io::loadPCDFile<pcl::PointXYZ>("input.pcd", *cloud) == -1) {
    return -1;
  }

  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue app_queue(default_queue.get_context(), default_queue.get_device());

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> input_dev(cloud, &app_queue);

  pcl::oneapi::PassThrough<pcl::PointXYZ> pass;
  pass.setQueue(app_queue);
  pass.setInputCloud(input_dev.makeShared());
  pass.setFilterFieldName("z");
  pass.setFilterLimits(0.0f, 1.5f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> filtered_dev;
  pass.filter(filtered_dev);

  pcl::oneapi::VoxelGrid<pcl::PointXYZ> voxel_grid;
  voxel_grid.setQueue(app_queue);
  voxel_grid.setInputCloud(filtered_dev.makeShared());
  voxel_grid.setLeafSize(0.01f, 0.01f, 0.01f);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> output_dev;
  voxel_grid.filter(output_dev);

  pcl::PointCloud<pcl::PointXYZ> output;
  output_dev.download(output);

  std::cout << "Filtered point count: " << output.size() << std::endl;
  return 0;
}
```

### SYCL Queue and Memory Lifecycle

The APIs in the `pcl::oneapi` namespace accept an application-owned `sycl::queue` through `setQueue()`. `PointCloudDev<T>` can also be constructed or uploaded with a queue. Use the same queue for a cloud and each filter, `KdTreeFLANN`, `search::KdTree`, or `NormalEstimation` that consumes it.

- Queue references are non-owning. Keep the application queue alive while any cloud, algorithm, or allocation retains it.
- Filter outputs and device-array $k$-NN and fixed-radius search outputs retain the configured queue.
- Input cloud storage and a filter queue must share a `sycl::context`. A mismatch throws `std::invalid_argument` before work is submitted.
- Without `setQueue()`, APIs use `pcl::oneapi::getDefaultQueue()` for backward compatibility.
- Operations synchronize internally where required. The current API does not expose `sycl::event` results or dependency inputs for asynchronous graph composition.
- `DeviceArray2D` is queue-aware. Device-array 2D $k$-NN outputs retain the KdTree queue.
- Use `DeviceArray<T>::adopt(data, size, queue)` or `PointCloudDev<T>::adopt(data, width, height, queue)` to attach application-allocated USM without copying or transferring ownership. Free the allocation only after every PCL object that references it is destroyed.

