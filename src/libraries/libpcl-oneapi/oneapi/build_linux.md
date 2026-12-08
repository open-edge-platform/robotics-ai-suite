
# Building PCL oneAPI Extension on Linux

This guide walks through configuring, building, and testing the **PCL oneAPI Extension** (`libpcl-oneapi`) on supported Linux distributions (Ubuntu 22.04 / 24.04 / 26.04 LTS).

The extension provides native SYCL 2020 and oneDPL acceleration for Point Cloud Library algorithms under the `pcl::oneapi` namespace, targeting Intel® Arc™ GPUs, Intel® Data Center GPUs, and OpenCL/SYCL CPU devices.

---

## 1. Prerequisites

### Intel® oneAPI Base Toolkit
Install the Intel® oneAPI Base Toolkit (version 2026.1 or newer), which provides the `icpx` SYCL compiler, oneDPL, and oneTBB.
- Follow the official [Intel® oneAPI Installation Guide for Linux](https://www.intel.com/content/www/us/en/developer/tools/oneapi/base-toolkit-download.html).
- Ensure the environment setup script is available at `/opt/intel/oneapi/setvars.sh`.

### GPU Drivers (For Intel® GPU Execution)
If targeting Intel® discrete or integrated GPUs, install the Intel compute runtime and Level Zero drivers:
- [Intel® GPU Driver Installation Guide for Linux](https://dgpu-docs.intel.com/driver/client/overview.html)

### System Dependencies
Install build tools and required library dependencies:

```bash
# Ubuntu / Debian
sudo apt update
sudo apt install -y cmake ninja-build build-essential g++ gfortran \
  libflann-dev libeigen3-dev libtbb-dev libgtest-dev \
  libbenchmark-dev lld
```

---

## 2. Paired FLANN oneAPI Dependency

The oneAPI extension uses [`flann-oneapi`](https://github.com/open-edge-platform/robotics-ai-suite/tree/main/src/libraries/libflann-oneapi) for device-accelerated KdTree and nearest-neighbor spatial searches.

Build and install `flann-oneapi` before configuring PCL:

```bash
source /opt/intel/oneapi/setvars.sh

# Clone and build flann-oneapi
git clone https://github.com/open-edge-platform/robotics-ai-suite.git
cd robotics-ai-suite/src/libraries/libflann-oneapi
make install

# Export the flann-oneapi prefix for PCL
export FLANN_ONEAPI_SOURCE_DIR="$PWD"
export FLANN_ONEAPI_PREFIX="$FLANN_ONEAPI_SOURCE_DIR/build/install"
```

---

## 3. Building PCL oneAPI

### Option A: Standalone Extension Build (Recommended)
Builds only the oneAPI extension adapter layer against an existing PCL installation:

```bash
cd /path/to/libpcl-oneapi
source /opt/intel/oneapi/setvars.sh

# Configure and build using Makefile helper
make standalone

# Or configure and build directly with CMake presets
cmake --preset oneapi-2026.1
cmake --build --preset oneapi-2026.1
cmake --install build/oneapi-extension-2026.1
```

### Option B: Full Integrated PCL Build
Builds classical PCL along with all oneAPI accelerated modules:

```bash
cd /path/to/libpcl-oneapi
source /opt/intel/oneapi/setvars.sh

# Build full tree
make full

# Or using CMake presets directly
cmake --preset oneapi-full-2026.1
cmake --build --preset oneapi-full-2026.1
```

---

## 4. Testing

### Run Installed-Extension Tests
```bash
make test-installed
```

### Run Release and Staged Consumer Tests
```bash
make release-test
```

### Running with Specific SYCL Devices
Use the `ONEAPI_DEVICE_SELECTOR` environment variable to choose the compute backend:

```bash
# Run on Intel GPU via Level Zero:
ONEAPI_DEVICE_SELECTOR=level_zero:gpu make test-installed

# Fallback to CPU execution:
ONEAPI_DEVICE_SELECTOR=opencl:cpu make test-installed
```

---

## 5. Benchmarking

Performance tests use Google Benchmark and are located under `benchmarks/oneapi/`:

```bash
# Build benchmarks with the full preset
cmake --preset oneapi-full-2026.1 -DBUILD_benchmarks=ON
cmake --build build/oneapi-full-2026.1 --target run_benchmarks

# Run a specific benchmark on GPU
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_filters
```

For advanced workflows, queue injection details, and development guidelines, refer to [DEV_GUIDE.md](../DEV_GUIDE.md) and [oneapi/README.md](README.md).
