# oneAPI Developer Guide

This guide covers the paired PCL and FLANN oneAPI development workflow on
supported Linux hosts. Detailed PCL dependency installation and build commands
are in [oneapi/README.md](oneapi/README.md).

## Prerequisites

- Intel oneAPI 2026.1 or newer under `/opt/intel/oneapi`
- CMake 3.25 or newer and Ninja
- A checkout of `flann-oneapi-robotics`
- System FLANN 1.9.2 development files, Eigen, TBB, and GTest
- LLVM lld linker (`lld`) for accelerated linking (optional, falls back to default `ld`)

On the remote host, set the shared inputs once per shell:

```sh
export FLANN_ONEAPI_SOURCE_DIR=/absolute/path/to/flann-oneapi-robotics
export FLANN_ONEAPI_PREFIX="$FLANN_ONEAPI_SOURCE_DIR/build/install"
```

System FLANN supplies the CPU headers and libraries. The paired checkout installs
only the native SYCL extension headers, library, and package metadata into
`FLANN_ONEAPI_PREFIX`.

## Configure and Build

Build and install the FLANN extension before configuring PCL. Its scoped install
does not replace the system FLANN package.

```sh
make -C "$FLANN_ONEAPI_SOURCE_DIR" install

make configure
make build
make test-installed
```

Start with `--parallel 2` on shared or memory-constrained machines. Increase it
only after observing the peak memory use; SYCL template compilation can make
unbounded parallel builds consume substantial memory.

The Makefile initializes the oneAPI environment before every configure, build,
install, and test action. Set `FULL_BUILD_PRESET`, `TEST_PRESET`,
`ONEAPI_SET_VARS`, or `JOBS` to override its defaults. The extension preset
writes `compile_commands.json` to `build/oneapi-extension-2026.1`; the full
PCL preset writes it to `build/oneapi-full-2026.1`.

When `BUILD_ONEAPI=ON`, CMake compiles and links a minimal SYCL queue program
with the configured compiler before discovering oneAPI dependencies or adding
oneAPI modules. Configuration fails with an actionable error unless the
compiler supports `-fsycl`. Use the Intel oneAPI `icpx` compiler supplied by
the initialized oneAPI environment.

For shorter edit-build cycles, use the `oneapi-full-fast-link` preset. It uses
SYCL `per_source` device-code splitting rather than the default `per_kernel`,
reducing device-link packaging work. Keep the default for release candidates
until cold-start behavior has been measured on the target device.

## Release Build and Consumer Validation

The `full` targets deliberately build only the integrated PCL libraries. Use
the release workflow to build the complete library distribution and validate it
as an installed downstream dependency:

```sh
make clean
make release-build
make release-test
```

`make release-build` configures, builds, and installs the full PCL tree with
tests, global tests, benchmarks, applications, tools, and examples enabled. It
then builds and installs the standalone oneAPI extension against that exact PCL
install, and configures and builds the staged external consumer. The standalone
package is required because it owns the extension's KdTree and search libraries
independently of integrated PCL.

`make release-test` builds the staged external consumer in
`build/oneapi-staged-consumer`, runs its component-level CTest suite, and runs
the integrated PCL CTest suite. The staged consumer resolves PCL from
`build/install`, oneAPI components from `build/oneapi-install`, and
flann-oneapi from `FLANN_ONEAPI_PREFIX`.

On headless hosts without VTK, PCL disables visualization and applications;
the release configuration also excludes `tests_outofcore`, whose test target
links visualization. Install the VTK development dependencies to qualify those
artifacts.

Release builds enable benchmarks by default and require the Google Benchmark
CMake package. On a host where that dependency is intentionally unavailable,
use `make release-build RELEASE_BUILD_BENCHMARKS=OFF` and record that the
benchmark artifact was not built. Do not use this override for release
qualification.

OneAPI performance measurement uses Google Benchmark targets and is excluded
from CTest and `make release-test`. Fixed speedup ratios vary with the selected
device, driver, and workload shape, so they are not correctness or release
qualification checks. Benchmark names distinguish host-facing/end-to-end work
from device-resident work, and device-resident measurements wait for the
selected queue where the public operation does not already synchronize.
Detailed comparative results across hardware architectures and instructions
for adding new machines are in [benchmarks/README.md](benchmarks/README.md).

The migrated oneAPI KdTree benchmark can be run through its CMake target after
a benchmark-enabled configuration:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_kdtree
```

It reports `oneapi_kdtree/end_to_end_host` and
`oneapi_kdtree/device_resident` separately. The device-resident measurement
waits for the selected queue and uses Google Benchmark manual timing.

The migrated oneAPI filter benchmarks cover host-input/device-output
PassThrough and VoxelGrid workloads plus device-resident
StatisticalOutlierRemoval:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_filters
```

The migrated oneAPI octree benchmark measures device-resident radius search,
approximate-nearest search, and KNN search after the cloud upload and tree
construction:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_octree
```

The migrated oneAPI features benchmark measures device-resident normal
estimation with KNN search, radius search, and radius search against a separate
surface:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_features
```

The migrated oneAPI registration benchmark measures host-facing ICP and
SampleConsensusInitialAlignment with precomputed FPFH descriptors:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_registration
```

The migrated oneAPI sample-consensus benchmark measures plane RANSAC with the
legacy $0.03$ distance threshold and $10,000$ iteration limit:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_sample_consensus
```

The migrated oneAPI search benchmark measures host-facing multi-query KNN and
radius searches through `pcl::oneapi::search::KdTree`:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_search
```

The migrated oneAPI segmentation benchmark measures device-resident plane SAC
segmentation with 50 iterations and a $0.01$ distance threshold:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_segmentation
```

The migrated oneAPI surface benchmark measures host-input Moving Least Squares
with SIMPLE and ORTHOGONAL projection:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  cmake --build build/oneapi-full-2026.1 --target run_benchmark_oneapi_surface
```

When Qhull is available, `run_benchmark_oneapi_surface_convex_hull` additionally
measures the host-facing pseudo-convex-hull pipeline.

For a clean dependency rebuild after updating flann-oneapi, rebuild and install
the paired flann-oneapi checkout before `make release-build`. Do not reuse a
staged consumer build directory from a different PCL, oneAPI extension, or
flann-oneapi binary set.

## Runtime Readiness

SYCL device images can be loaded or JIT-compiled on their first use. A
latency-sensitive downstream application should not report ready immediately
after constructing PCL objects or allocating device memory. During its
readiness check, select the intended device, create the production queues and
buffers, execute representative operations for each feature path enabled in
the live pipeline, and wait for their completion. This makes device-image
loading and compilation part of startup rather than the first live frame.

Warm only normal operating modes. Rare or explicitly enabled features may stay
lazy and should be warmed when that mode is enabled.

## Application-Owned SYCL Resources

OneAPI algorithms use the default queue when no queue is selected. Applications
can instead call `setQueue(sycl::queue&)` on supported algorithms; the library
stores a non-owning reference and routes its allocations and device work through
that queue. The caller must keep the queue alive while an algorithm or any
library-owned device result that uses it remains alive.

Caller-owned `PointCloudDev` and `DeviceArray` inputs must share the selected
queue's SYCL context. Algorithms reject mismatched contexts with
`std::invalid_argument` before submission. Results allocated by the library use
the selected queue. Current public operations synchronize internally where
needed; the release API does not expose SYCL events or dependency chaining.

## VS Code and clangd

Use Intel's bundled clangd, not the system clangd, for IntelLLVM SYCL:

```json
{
  "C_Cpp.intelliSenseEngine": "disabled",
  "clangd.path": "/opt/intel/oneapi/compiler/latest/bin/compiler/clangd",
  "clangd.arguments": [
    "--background-index",
    "--enable-config",
    "--completion-style=detailed",
    "--header-insertion=never",
    "--query-driver=/opt/intel/oneapi/compiler/latest/bin/icx,/opt/intel/oneapi/compiler/latest/bin/icpx"
  ]
}
```

Create a local `.clangd` in each checkout after the corresponding preset has
configured it. These files are intentionally ignored because clangd needs
absolute checkout paths.

PCL `.clangd`:

```yaml
CompileFlags:
  CompilationDatabase: /absolute/path/to/pcl-oneapi-robotics/build/oneapi-2026.1
  Compiler: /opt/intel/oneapi/compiler/latest/bin/icpx

---
If:
  PathMatch: oneapi/.*/include/pcl/oneapi/.*\.(h|hpp)
CompileFlags:
  Add:
    - -xc++

---
If:
  PathMatch: oneapi/utils/include/pcl/oneapi/.*\.(h|hpp)
CompileFlags:
  Add:
    - -I/absolute/path/to/pcl-oneapi-robotics/oneapi/utils/include
    - -isystem
    - /opt/intel/oneapi/dpl/latest/include
    - -fsycl
```

FLANN `.clangd`:

```yaml
CompileFlags:
  CompilationDatabase: /absolute/path/to/flann-oneapi-robotics/build/oneapi-2026.1
  Compiler: /opt/intel/oneapi/compiler/latest/bin/icpx
  Add:
    - -isystem
    - /opt/intel/oneapi/dpl/latest/include

---
If:
  PathMatch: src/cpp/flann/algorithms/dpcpp/.*\.(h|hpp)
CompileFlags:
  Add:
    - -xc++
```

Restart clangd after changing either local configuration. Direct `clangd
--check` messages about unavailable code actions are not source diagnostics;
rely on compiler diagnostics and the CMake/CTest validation for correctness.

## Validation Baseline

The current verified baseline is:

- FLANN `flann_oneapi` and `flann_oneapi_static` build and install without
  duplicating the system FLANN package.
- PCL and standalone extension builds include all supported oneAPI components:
  common, utils, kdtree, search, features, filters, octree, registration,
  sample consensus, segmentation, surface, and surface_omp.
- The staged installed-package consumer builds and runs all eight isolated
  component consumers without locally duplicating SYCL compile or link flags.
- Release CTest and focused GPU validation cover application-owned queues for
  KdTree/search, filters, normals, octree, sample consensus, segmentation,
  registration, and MLS.

Qhull-enabled pseudo-convex-hull functional and benchmark validation remains
pending on a host with the Qhull development package. CI replacement and Debian
packaging remain separate release tasks.