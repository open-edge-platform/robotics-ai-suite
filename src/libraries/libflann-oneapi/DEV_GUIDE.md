# oneAPI Developer Guide

This guide covers standalone FLANN oneAPI development on supported Linux hosts.
PCL consumes the installed `flann_oneapi::flann_oneapi` target, but FLANN can be built and
validated independently.

## Prerequisites

- Intel oneAPI 2026.1 or newer under `/opt/intel/oneapi`
- CMake 3.25 or newer and Ninja
- System TBB, oneDPL, LZ4, and GTest packages
- Google Benchmark development package when `BUILD_BENCHMARKS=ON`
- HDF5 development package for the optional `cloud.h5` benchmark
- `clang-format`, the oneAPI `clang-tidy`, and `uv` for quality checks

The following package sets cover the supported package managers:

```sh
# Debian or Ubuntu
sudo apt install cmake ninja-build libtbb-dev liblz4-dev libgtest-dev \
  libbenchmark-dev libhdf5-dev

# Fedora
sudo dnf install cmake ninja-build tbb-devel lz4-devel gtest-devel \
  google-benchmark-devel hdf5-devel intel-compute-runtime intel-level-zero oneapi-level-zero
```

Initialize the compiler environment:

```sh
source /opt/intel/oneapi/setvars.sh --force
```

Install the CMake formatting and linting tools in an isolated `uv` environment:

```sh
uv tool install --with pyyaml cmakelang
```

## Make Workflow

Use `make` as the entry point for local builds and developer checks. `make help`
lists all targets. The principal commands are `make install`, `make test-gpu`,
`make consumer`, `make benchmark`, `make package`, and `make quality`.
`make container-package` produces Ubuntu, Debian, and Fedora package artifacts
in clean Docker builders; `make container-validate-ubuntu`,
`make container-validate-debian`, and `make container-validate-fedora` run
packaged unit test and consumer checks with `/dev/dri`.

Formatting is defined by `.clang-format` and `.cmake-format.yaml`; C++ linting
is defined by `.clang-tidy`. Run `make format` to rewrite files and
`make quality` for non-mutating whitespace, formatting, CMake, and DPCPP
clang-tidy checks. `make release-check` runs the core release gate: quality,
GPU tests, fuzzing, clean Ubuntu/Fedora package builds, and packaged GPU
consumer validation.

## Configure, Build, and Install

```sh
cmake --preset oneapi-latest
cmake --build --preset oneapi-latest --target flann_oneapi flann_oneapi_static --parallel 2
cmake --install build/oneapi-latest
```

Start with `--parallel 2` on shared or memory-constrained machines. Increase it
only after observing peak memory use; SYCL template compilation can consume
substantial memory with unbounded parallel builds.

The preset enables `BUILD_DPCPP_LIB`, exports `compile_commands.json`, and
installs `flann_oneapi::flann_oneapi` and
`flann_oneapi::flann_oneapi_static` under `build/install`.

## Exported Consumer Check

The fixture in `dev/oneapi-consumer` verifies the installed CMake package
without relying on PCL:

```sh
cmake -S dev/oneapi-consumer -B build/oneapi-consumer \
  -DCMAKE_PREFIX_PATH="$PWD/build/install" \
  -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx
cmake --build build/oneapi-consumer --parallel 2
./build/oneapi-consumer/flann-oneapi-consumer
./build/oneapi-consumer/flann-oneapi-consumer-static
```

Use `make consumer` to perform the same installed-package check. Local DEB and
RPM generation requires the corresponding native packaging tools; use the
container package targets for reproducible cross-distribution validation.

## DPCPP Test Target

With `BUILD_TESTS=ON` and GTest available, the project builds `flanntest_dp`. If
GTest is unavailable, configuration warns and omits this target. Run the
registered test from any directory after selecting the desired SYCL device:

```sh
ctest --preset oneapi-latest
```

Confirm that oneAPI can see a Level Zero GPU, then run the GPU-specific preset:

```sh
sycl-ls
ctest --preset oneapi-latest-gpu
```

The GPU preset sets `ONEAPI_DEVICE_SELECTOR=level_zero:gpu` and fails rather
than silently falling back to a CPU device when no Level Zero GPU is available.

## DPCPP Fuzzer

The host-instrumented libFuzzer target compares CPU and oneAPI kNN and radius
results using deterministic point clouds decoded from each input. Run its
bounded smoke preset with:

```sh
cmake --build --preset oneapi-latest --target fuzzertest_dp --parallel 2
ctest --preset oneapi-latest-fuzzer
```

The smoke test copies the seed corpus into the build tree before each run, so
libFuzzer mutations do not modify tracked source files.

## CPU and oneAPI Benchmark

The opt-in Google Benchmark executable compares stock FLANN's single KD-tree
with the oneAPI 3D KD-tree using identical deterministic datasets. It measures
index construction, warmed batched kNN, and bounded radius search separately;
verifies oneAPI results against CPU results outside the timed region; and uses
wall-clock time for GPU work.

Benchmark implementations are split by workload under `benchmark/`, with
shared data generation, validation, index factories, counters, and USM
ownership in `benchmark_common`. All normal workloads link directly into one
executable and can be selected with `--benchmark_filter`.

```sh
cmake --preset oneapi-latest-benchmark
cmake --build --preset oneapi-latest-benchmark --parallel 2
mkdir -p build/benchmarks
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  ./build/oneapi-latest-benchmark/bin/flann_oneapi_benchmark \
  --benchmark_repetitions=5 \
  --benchmark_report_aggregates_only=true \
  --benchmark_out=build/benchmarks/flann-oneapi.json \
  --benchmark_out_format=json
```

Dataset size, query count, and neighbor count appear in each benchmark name in
that order. The broad matrix covers 10K, 100K, and 1M dataset points; query
batches of 16, 256, and 4096; and $k$ values of 1, 8, and 32.

Available benchmark tracks are:

- `cpu_build` and `oneapi_build` measure index construction.
- `cpu_knn` and `oneapi_knn` measure end-to-end warmed kNN calls, including
  the oneAPI path's per-call allocation and transfer costs.
- `cpu_knn_crossover` and `oneapi_knn_crossover` extend the 100K-point kNN
  comparison to 16K and 64K query batches.
- `cpu_real_cloud_knn` and `oneapi_real_cloud_knn` compare prebuilt CPU and
  oneAPI 3D indexes with the bundled `datasets/cloud.h5` point cloud and its
  supplied query set at k=8. HDF5 support is optional: the cases are omitted
  when its development headers and libraries are unavailable.
- `oneapi_knn_shared_usm` retains query and output buffers in shared USM and
  enables `matrices_in_gpu_ram`. This isolates repeated traversal cost from
  the allocations and transfers included in the end-to-end `oneapi_knn`
  measurements; it is diagnostic, not an API-level replacement.
- `cpu_radius` and `oneapi_radius` compare capped radius searches at 100K
  points and 256, 4096, or 16K queries. Their density-scaled radius targets
  more candidates than the fixed 8- or 32-neighbor output cap, keeping result
  memory bounded.
- `cpu_stream_pipeline` and `oneapi_stream_pipeline` model a serial stream of
  changing point-cloud frames. Each timed iteration copies a new synthetic
  frame into a persistent input slot, rebuilds the index, queries every point,
  and destroys frame-specific index state. The oneAPI path retains its input
  and output buffers in shared USM across frames. Counters report ingest,
  build, search, and teardown latency separately, along with frame throughput.
  Untimed validation also warms first-use GPU initialization, so this measures
  steady-state rather than cold-start latency.
- `cpu_index_reuse` and `oneapi_index_reuse` build a fixed 100K-point index
  once per cycle and process 1, 2, 4, 8, or 16 temporally coherent 16K-query
  batches at k=8. Persistent oneAPI shared-USM query and output slots isolate
  how index reuse amortizes construction while retaining query ingestion.
- `cpu_lidar_radius_{near,middle,far}` and
  `oneapi_lidar_radius_{near,middle,far}` use a synthetic 64-ring rotating
  LiDAR scene with ground returns, background surfaces, vertical objects,
  occlusion, and range-dependent noise. The 0-10 m, 10-35 m, and beyond-35 m
  bands use 0.5 m, 1.0 m, and 2.0 m radii with a 32-neighbor cap, at 4K and
  16K queries per call. Additional cases cover 250K points with 32K queries,
  every unique point in each 100K-point band, and a three-call adaptive search
  over the complete 100K-point frame. These search timings use a prebuilt index.
- `cpu_lidar_adaptive_dbscan` and `oneapi_lidar_adaptive_dbscan` extend the
  all-band search into a deterministic host-side DBSCAN expansion at 100K and
  250K points. They use `min_points=8`, a 128-neighbor safety cap, and reserve
  1% of each fixed-size scene as isolated returns so core, border, and noise
  control flow are exercised. CPU/GPU neighborhood distances and canonical
  cluster memberships are validated before timing.
- `oneapi_lidar_resident_dbscan` keeps band queries, fixed-stride indices,
  counts, and distance scratch in caller-owned shared USM. A single bounded
  traversal per band replaces the count/scan/result passes, remaps indices on
  device, and returns no distances because DBSCAN does not consume them. It
  uses the same scenes, caps, host expansion, and canonical validation as the
  ordinary API track.
- `oneapi_lidar_per_query_radius_dbscan` stores one squared radius per query
  and searches the full frame in original point order. This replaces three
  homogeneous range-band traversals with one mixed-radius traversal while
  preserving the resident output contract and DBSCAN validation.
- `cpu_lidar_dbscan_cap_sweep` and `oneapi_lidar_dbscan_cap_sweep` vary the
  fixed neighborhood capacity through 32, 64, 128, and 256 on the 100K scene.
  They report cap-hit rate, equivalent resident output/scratch capacity, and
  canonical label changes against the 256-cap result. CPU and oneAPI canonical
  clustering must agree at every tested cap before timing.
- `cpu_lidar_dbscan_pipeline` and `oneapi_lidar_dbscan_pipeline` measure the
  complete serial lifecycle across four rigidly transformed frames: ingest,
  index construction, all-point adaptive radius search, host DBSCAN expansion,
  and index teardown. A 50K/100K/150K/200K/250K sweep measures scaling across
  filtered through dense frames. Rigid transforms change every frame's
  coordinates while preserving neighborhood geometry and range-band
  membership. The oneAPI path retains its query and result buffers and
  validates all four frames against CPU before timing.

### Benchmark Rationale

Each track isolates a different cost or deployment pattern. No single result is
intended to predict every FLANN workload.

| Track | Why it is tested | Value of the result |
| --- | --- | --- |
| Index build | A changing point cloud requires a new tree before queries can run. The 10K, 100K, and 1M sizes span filtered frames, common LiDAR frames, and accumulated or map-scale clouds. | Establishes the fixed GPU cost that search speedup must amortize and identifies whether construction itself scales favorably. |
| End-to-end kNN | The public API allocates device buffers and transfers queries/results on every call. Dataset sizes of 10K-1M, batches of 16-4096, and k values of 1/8/32 vary tree depth, launch utilization, and output volume independently. | Represents ordinary caller-visible latency and identifies workloads where acceleration is beneficial without changing memory ownership. |
| kNN crossover | The broad kNN matrix ends near the observed break-even point. Extending a fixed 100K dataset to 16K and 64K queries increases parallel work without changing tree size. | Locates the batch size at which GPU throughput consistently outweighs dispatch, allocation, and transfer overhead. |
| Real cloud kNN | `cloud.h5` is the repository's existing float 3D point-cloud fixture, with a paired query array used by CPU KD-tree tests. Dataset loading and CPU/oneAPI validation occur outside the timed loop. | Tests caller-visible search latency on a fixed non-synthetic spatial distribution using identical queries and k=8. |
| Resident kNN | Long-lived robotics pipelines can retain query and result buffers in shared USM. Testing 256-64K queries at k=1/8/32 separates traversal from repeated allocation and transfer. | Quantifies the optimization ceiling available to an integrated PCL pipeline and shows how much ordinary API overhead costs. It is diagnostic, not default API behavior. |
| Bounded radius | Clustering uses variable-size neighborhoods rather than a fixed k. Density-scaled radii request more candidates than fixed 8/32 output caps at 256, 4096, and 16K queries. | Measures radius traversal under controlled output memory, reveals batch crossover, and distinguishes neighborhood density from unbounded result-materialization cost. |
| Changing-frame stream | A sensor pipeline receives a new cloud every frame. The 50K/100K/250K sizes and k=8/32 cases include persistent-buffer ingestion, mandatory tree rebuild, all-points search, and teardown. | Reports steady-state frame latency and FPS while attributing time to pipeline stages; it answers whether search gains survive per-frame rebuilding. |
| Index reuse | Localization, mapping, and multi-stage perception may query one fixed cloud repeatedly. Reuse counts of 1/2/4/8/16 hold the 100K index and 16K-query batch constant. | Shows how quickly construction is amortized and provides a practical minimum index lifetime for GPU acceleration. |
| Long-duration soak | Short medians can hide first-use initialization, synchronization stalls, allocator growth, and thermal or frequency effects. One thousand changing 100K-point frames provide a latency distribution rather than one central value. | Supplies p50/p95/p99/maximum latency, sustained FPS, stage tails, and RSS change for real-time budgeting and stability assessment. |
| LiDAR-shaped radius | Uniform volumes do not reproduce angular sampling, surfaces, occlusion, or range-dependent density. Near/middle/far bands and several query scales exercise those regimes explicitly. | Tests whether conclusions from generic radius searches survive a sensor-shaped workload and approximates the neighborhood-query portion of adaptive clustering. |
| Adaptive DBSCAN proxy | Search-only speedups may disappear when clustering requires larger neighborhoods, full result materialization, and irregular frontier expansion. A 128-neighbor cap is high enough to stress this path without unbounded memory. | Determines whether accelerated neighborhood search improves complete clustering work, attributes time between search and host expansion, and validates equivalent cluster membership. |
| Resident DBSCAN architecture | The ordinary radius API pays for per-call allocation, a count and scan pass, distance output, host index remapping, and nested vectors even though DBSCAN only needs bounded index neighborhoods. | Measures the gain from changing data ownership and output contracts without changing hardware or clustering semantics, showing whether architecture review itself can move the CPU/GPU crossover. |
| Per-query adaptive radius | Range-adaptive clustering normally partitions queries and launches once per radius. A resident radius array can express the same policy in one traversal launch, but mixes traversal depths within the dispatch. | Measures whether reduced launch and partitioning overhead outweighs divergence from heterogeneous radii; it should be compared with the homogeneous resident-band path rather than assumed faster. |
| DBSCAN neighbor cap | Bounded neighborhoods make memory predictable, but a low cap can discard graph edges while a high cap increases traversal, replacement work, transfer volume, and scratch storage. | Quantifies latency and memory versus clustering stability, reports how often rows reach capacity, and identifies where larger result sets reverse the CPU/GPU advantage. |
| Changing-frame DBSCAN pipeline | Prebuilt-index clustering omits the mandatory rebuild when every sensor frame supplies a new cloud. Four rigid transforms preserve a known clustering result while forcing fresh ingestion and index construction. Five cloud sizes distinguish scaling from an endpoint comparison. | Determines whether resident search gains survive the complete serial frame lifecycle, attributes total latency among stages, and estimates how CPU and GPU cost grow per additional point. |

The common parameter choices also have specific intent:

- 10K points represents aggressively filtered input; 100K approximates a
  common single LiDAR frame; 250K and 1M represent dense, accumulated, or
  map-scale clouds.
- Query batches from 16 through 64K span latency-sensitive request/response use
  through highly parallel frame processing.
- k=1 measures traversal with minimal output, k=8 is representative of compact
  local neighborhoods, and k=32 increases traversal and result pressure.
- Five repetitions and median reporting reduce transient noise for normal
  benchmarks; the dedicated soak test measures the tails that medians omit.

### Bundled Dataset Provenance

The checked-in `datasets/cloud.h5` is a valid HDF5 file and existing CPU
tests load its `dataset` and `query` arrays as three-dimensional floats. It is
therefore the only bundled fixture suitable for the current oneAPI 3D index.
The bundled file's MD5 is `e2144d43465da8c5d5fb16e9a312c4f5`, while the legacy
download manifest in `test/CMakeLists.txt` records
`dfc77bad391a3ae739a9874f4a5dc0d7`. The other checked-in SIFT files also differ
from that manifest, except `brief100K.h5`. Treat the real-cloud benchmark as a
comparison over the checked-in fixture until the upstream checksum provenance
is reconciled; do not silently replace the data based on the legacy manifest.

The range bands represent distinct neighborhood-search regimes rather than
arbitrary partitions:

| Band | Range | Radius | Why it is tested | Value of the result |
| --- | ---: | ---: | --- | --- |
| Near | 0-10 m | 0.5 m | Ground and nearby object returns are dense and commonly saturate the neighbor cap. | Exposes traversal divergence and output pressure in the highest-density region where CPU locality is strongest. |
| Middle | 10-35 m | 1.0 m | This is a typical object-detection and tracking range, with moderate angular spacing and mixed ground/object surfaces. | Represents the most operationally common balance of density, radius, and cluster detail. |
| Far | Beyond 35 m | 2.0 m | Angular sampling produces sparse, widely spaced returns, so adaptive clustering needs a larger radius. | Tests whether larger batches and radii provide enough parallel work to overcome GPU dispatch and transfer costs. |

The query variants answer complementary questions:

- 4K and 16K queries locate the CPU/GPU batch-size crossover without changing
  the 100K-point scene.
- 250K points with 32K unique queries model a denser sensor or accumulated
  scan while holding query count constant across bands.
- Full-band cases query every unique return in one band, avoiding repeated
  samples and showing the maximum useful parallelism for that range regime.
- The adaptive search pass executes all three full bands sequentially against
  one prebuilt index. It approximates the neighborhood-query portion of one
  clustering frame while keeping index construction and DBSCAN expansion
  separately measurable.

### Implementing Resident oneAPI Search

The resident kNN, stream, index-reuse, and DBSCAN tracks follow the same
implementation pattern. Use it when a pipeline repeatedly executes a search
with stable maximum dimensions:

- Create one `sycl::queue`, construct the oneAPI index with that queue, and
  allocate every resident buffer from the same queue/context.
- Allocate once for the maximum query and result capacities. For a smaller
  frame or batch, create `flann::Matrix` views with the active row count rather
  than reallocating storage.
- Keep the index alive while its dataset remains valid. Copy only new query or
  frame data into the persistent input slot.
- Set `SearchParams::matrices_in_gpu_ram` for resident matrix calls. This tells
  the existing kNN path not to allocate and copy replacement buffers.
- Match the output contract to the consumer. Do not request distances, sorting,
  nested vectors, or unbounded neighborhoods when the next stage only needs a
  bounded set of indices and a count.
- Consume only valid output entries. For resident radius search, row `r` owns
  `indices[r * max_neighbors ... r * max_neighbors + counts[r])`; remaining
  slots are capacity, not results.
- Synchronize at ownership boundaries, not between stages that can remain on
  device. The current search methods return after their kernels complete, so
  shared-USM results are host-readable when the call returns.

`radiusSearchResident` implements the narrow contract used by the optimized
DBSCAN track. Queries, fixed-stride indices, per-query counts, and distance
scratch are caller-owned shared USM. `max_neighbors` must be positive, and both
the index and distance matrices require at least
`query_count * max_neighbors` elements. Distance scratch is required to retain
the nearest bounded neighbors, but its contents are internal and are not
materialized as application output. Index remapping occurs on device.

The radius follows FLANN distance semantics. With `flann::L2<float>`, pass the
squared application radius. For example, a 0.5 m neighborhood uses `0.25f`.
The overload accepting `Matrix<DistanceType>` takes one squared radius per
query. That radius matrix must also use storage accessible from the index's
queue and contain at least `query_count` elements.

```cpp
constexpr std::size_t dimensions = 3;
constexpr std::size_t max_neighbors = 128;

sycl::queue queue{sycl::gpu_selector_v};
flann::KDTreeOneAPI3dIndex<flann::L2<float>> index(
    dataset, queue, flann::KDTreeOneAPI3dIndexParams(64));
index.buildIndex();

float* queries = sycl::malloc_shared<float>(query_count * dimensions, queue);
int* indices = sycl::malloc_shared<int>(query_count * max_neighbors, queue);
int* counts = sycl::malloc_shared<int>(query_count, queue);
float* distance_scratch =
    sycl::malloc_shared<float>(query_count * max_neighbors, queue);
if (!queries || !indices || !counts || !distance_scratch)
    throw std::bad_alloc();

flann::Matrix<float> query_matrix(queries, query_count, dimensions);
flann::Matrix<int> index_matrix(indices, query_count, max_neighbors);
flann::Matrix<int> count_matrix(counts, query_count, 1);
flann::Matrix<float> scratch_matrix(
    distance_scratch, query_count, max_neighbors);

flann::SearchParams search_params(-1);
search_params.max_neighbors = static_cast<int>(max_neighbors);
search_params.matrices_in_gpu_ram = true;

std::copy(frame_queries.begin(), frame_queries.end(), queries);
index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                           scratch_matrix, 0.25f, search_params);

for (std::size_t row = 0; row < query_count; ++row) {
    const int* neighbors = indices + row * max_neighbors;
    consume_neighbors(neighbors, counts[row]);
}

sycl::free(distance_scratch, queue);
sycl::free(counts, queue);
sycl::free(indices, queue);
sycl::free(queries, queue);
```

For a per-query policy, keep a resident radius array and replace the scalar
radius argument with its matrix view:

```cpp
flann::Matrix<float> radius_matrix(radii, query_count, 1);
index.radiusSearchResident(query_matrix, index_matrix, count_matrix,
                           scratch_matrix, radius_matrix, search_params);
```

Benchmark both scheduling strategies. Grouping queries by radius adds launches
and partitioning but keeps traversal behavior homogeneous; preserving original
query order in one launch removes that overhead but can increase divergence.

Production code should wrap USM allocations in RAII ownership, as
`benchmark/benchmark_common.h` does. Allocate before entering the frame loop
and free after the last dependent search. If query sizes are unpredictable,
results must be unbounded, distances are required by the consumer, or searches
are infrequent, prefer the ordinary radius API until profiling shows that its
more convenient ownership model is the limiting cost.

Treat equivalence validation as part of the optimization. Run the ordinary CPU
path and the resident path on deterministic inputs before timing, compare
distance multisets when distances are part of the contract, and compare the
downstream invariant when they are not. The DBSCAN benchmark compares
canonical cluster membership, core counts, and noise membership. Warm first-use
runtime initialization outside the timed region and report ingestion, build,
search, and consumption separately so a faster kernel cannot hide a slower
pipeline stage.

The separate `flann_oneapi_soak_benchmark` executable runs 1,000 changing
100K-point frames at k=8 by default. It records first-frame latency, p50, p95,
p99, maximum latency, build and search tails, throughput, and resident-memory
change. Periodic progress is outside manually recorded frame time. Override the
duration with `FLANN_SOAK_FRAMES` for a quick check:

```sh
FLANN_SOAK_FRAMES=10 ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  ./build/oneapi-2026.1-benchmark/bin/flann_oneapi_soak_benchmark
```

The `Soak benchmark FLANN oneAPI GPU` VS Code task builds and runs the default
campaign, writing `build/benchmarks/flann-oneapi-soak.json`.

### Hardware Telemetry

`bin/collect_hardware_stats.py` runs any command while sampling Linux hardware
counters into one versioned JSON report. It records:

- system utilization and current frequency for each active logical CPU;
- sampled workload CPU consumption and the logical CPUs on which its threads
  were observed;
- summaries grouped by physical package/core topology;
- package and subdomain power derived from readable RAPL `energy_uj` deltas;
- DRM GPU busy gauges, frequency, and active percentage derived from RC6 idle
  residency where those interfaces exist; and
- all readable hwmon temperature channels.

When `--qmassa-output` is supplied and `qmassa` is in `PATH`, the collector also
starts qmassa against the benchmark process tree. Its native JSON stream records
per-engine and per-client GPU use, frequency and throttling state, and memory.
Keeping this as a sidecar preserves compatibility with `qmassa replay` and
`qmassa plot`.

```sh
qmassa replay build/benchmarks/hardware/oneapi-100000-qmassa.jsons
qmassa plot build/benchmarks/hardware/oneapi-100000-qmassa.jsons
```

Run the `Profile FLANN pipeline hardware` task for the 100K oneAPI pipeline.
The defaults can be changed with `FLANN_TELEMETRY_IMPL=cpu`,
`FLANN_TELEMETRY_POINTS`, `FLANN_TELEMETRY_SECONDS`, and
`FLANN_TELEMETRY_INTERVAL`. Reports are written beneath
`build/benchmarks/hardware/`. The equivalent direct invocation is:

```sh
python3 bin/collect_hardware_stats.py \
  --output build/benchmarks/hardware/oneapi-100000-hardware.json \
  --qmassa-output build/benchmarks/hardware/oneapi-100000-qmassa.jsons \
  --interval 0.1 -- \
  env ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  ./build/oneapi-2026.1-benchmark/bin/flann_oneapi_benchmark \
  --benchmark_filter='^oneapi_lidar_dbscan_pipeline/100000/real_time$' \
  --benchmark_min_time=10s
```

CPU utilization from `/proc/stat` is system-wide. Workload thread placement is
sampled from `/proc/<pid>/task/*/stat`; a thread that migrates between samples
is attributed to its most recently observed logical CPU. RC6-derived GPU active
percentage measures time outside the idle state, not per-engine occupancy.
Benchmark setup occurs before Google Benchmark's timed loop, so use a sustained
minimum time to amortize setup in whole-process telemetry. Keep the sampling
interval and background load constant for comparisons.

The collector never elevates privileges. If RAPL domains exist but their
`energy_uj` files are not readable, power is marked unavailable with a reason
instead of reported as zero. Grant access through the host's normal powercap
policy before a power campaign. Devices without DRM utilization or RC6 counters
similarly retain CPU and thermal data while marking GPU telemetry unavailable.

On systems where RAPL is `0400 root:root`, use a dedicated trusted group and a
udev rule so permissions are restored whenever the powercap devices are
created. Do not make energy counters world-readable; they may expose a useful
side channel. Install the policy as root:

```sh
sudo groupadd --system --force rapl
sudo usermod --append --groups rapl "$USER"
printf '%s\n' \
  'ACTION=="add", SUBSYSTEM=="powercap", TEST=="energy_uj", RUN+="/usr/bin/chgrp rapl /sys%p/energy_uj", RUN+="/usr/bin/chmod 0440 /sys%p/energy_uj"' \
  | sudo tee /etc/udev/rules.d/70-rapl-access.rules >/dev/null
sudo udevadm control --reload-rules
sudo udevadm trigger --action=add --subsystem-match=powercap
```

Start a new login session after group membership changes, then verify access
with `test -r /sys/devices/virtual/powercap/intel-rapl/intel-rapl:0/energy_uj`.
This is preferable to a one-time `chmod` or ACL because sysfs permissions are
recreated after reboot or driver reload.

Use `--benchmark_list_tests` to obtain exact names for focused runs. Benchmarks
registered with wall-clock timing include a trailing `/real_time` component.

Run only the continuous-frame matrix with:

```sh
ONEAPI_DEVICE_SELECTOR=level_zero:gpu \
  ./build/oneapi-2026.1-benchmark/bin/flann_oneapi_benchmark \
  --benchmark_filter='^(cpu|oneapi)_stream_pipeline/' \
  --benchmark_repetitions=5 \
  --benchmark_report_aggregates_only=true \
  --benchmark_out=build/benchmarks/flann-oneapi-stream-pipeline.json \
  --benchmark_out_format=json
```

The stream benchmark is an all-points kNN pipeline over temporally coherent
synthetic frames. It does not model LiDAR geometry, adaptive-radius selection,
DBSCAN cluster expansion, or overlap between acquisition and computation. The
current synchronous index API requires a complete tree rebuild for each
changing frame, so a single persistent slot represents its available serial
pipeline boundary.

### Synthetic Results

These results were collected on 2026-08-28 using an Intel Iris Xe Graphics GPU,
Intel oneAPI DPC++/C++ Compiler 2026.1.1, the Level Zero backend, and Google
Benchmark 1.9.5. Times are five-repetition median wall-clock milliseconds.
Ratios are baseline time divided by optimized time; values above 1 favor the
optimized column. Rows are representative points from the available matrices,
not an aggregate across workloads.

| Test | Synthetic workload | Baseline | Optimized | Ratio |
| --- | --- | ---: | ---: | ---: |
| Build | 10K points | CPU 0.835 | oneAPI 17.872 | 0.05x |
| Build | 100K points | CPU 15.251 | oneAPI 54.593 | 0.28x |
| Build | 1M points | CPU 358.575 | oneAPI 465.530 | 0.77x |
| End-to-end kNN | 100K points, 4096 queries, k=8 | CPU 5.989 | oneAPI 5.263 | 1.14x |
| End-to-end kNN | 100K points, 16K queries, k=8 | CPU 21.859 | oneAPI 15.623 | 1.40x |
| End-to-end kNN | 100K points, 64K queries, k=8 | CPU 99.378 | oneAPI 60.425 | 1.64x |
| Resident kNN | 100K points, 16K queries, k=8 | oneAPI API 15.623 | shared USM 7.835 | 1.99x |
| Resident kNN | 100K points, 64K queries, k=8 | oneAPI API 60.425 | shared USM 25.339 | 2.38x |
| Bounded radius | 100K points, 256 queries, cap=8 | CPU 0.364 | oneAPI 9.527 | 0.04x |
| Bounded radius | 100K points, 16K queries, cap=8 | CPU 42.419 | oneAPI 19.611 | 2.16x |
| Changing-frame stream | 50K points/frame, k=8 | CPU 65.856 | oneAPI 56.809 | 1.16x |
| Changing-frame stream | 100K points/frame, k=8 | CPU 138.396 | oneAPI 90.580 | 1.53x |
| Changing-frame stream | 250K points/frame, k=8 | CPU 381.357 | oneAPI 264.844 | 1.44x |
| Index reuse | 1 x 16K-query batch/build, k=8 | CPU 32.560 | oneAPI 20.558 | 1.58x |
| Index reuse | 2 x 16K-query batches/build, k=8 | CPU 52.475 | oneAPI 23.230 | 2.26x |
| Index reuse | 4 x 16K-query batches/build, k=8 | CPU 94.110 | oneAPI 30.163 | 3.12x |
| Index reuse | 8 x 16K-query batches/build, k=8 | CPU 179.715 | oneAPI 41.389 | 4.34x |
| Index reuse | 16 x 16K-query batches/build, k=8 | CPU 343.795 | oneAPI 65.750 | 5.23x |
| 1,000-frame soak, average | 100K points/frame, k=8 | CPU 167.587 (5.97 FPS) | oneAPI 124.675 (8.02 FPS) | 1.34x |
| 1,000-frame soak, p50 | 100K points/frame, k=8 | CPU 153.443 | oneAPI 101.357 | 1.51x |
| 1,000-frame soak, p95 | 100K points/frame, k=8 | CPU 234.802 | oneAPI 344.621 | 0.68x |
| 1,000-frame soak, p99 | 100K points/frame, k=8 | CPU 472.520 | oneAPI 417.053 | 1.13x |
| 1,000-frame soak, maximum | 100K points/frame, k=8 | CPU 1030.082 | oneAPI 473.168 | 2.18x |
| LiDAR radius, near | 100K points, 4096 queries, cap=32 | CPU 12.319 | oneAPI 22.741 | 0.54x |
| LiDAR radius, near | 100K points, 16K queries, cap=32 | CPU 48.976 | oneAPI 52.419 | 0.93x |
| LiDAR radius, middle | 100K points, 4096 queries, cap=32 | CPU 8.779 | oneAPI 24.807 | 0.35x |
| LiDAR radius, middle | 100K points, 16K queries, cap=32 | CPU 35.848 | oneAPI 37.461 | 0.96x |
| LiDAR radius, far | 100K points, 4096 queries, cap=32 | CPU 9.418 | oneAPI 13.599 | 0.69x |
| LiDAR radius, far | 100K points, 16K queries, cap=32 | CPU 36.849 | oneAPI 31.074 | 1.19x |
| LiDAR radius, near | 250K points, 32K queries, cap=32 | CPU 102.470 | oneAPI 100.369 | 1.02x |
| LiDAR radius, middle | 250K points, 32K queries, cap=32 | CPU 81.012 | oneAPI 84.351 | 0.96x |
| LiDAR radius, far | 250K points, 32K queries, cap=32 | CPU 93.185 | oneAPI 68.035 | 1.37x |
| LiDAR full band, near | 100K-point scene, 55.4K queries, cap=32 | CPU 198.696 | oneAPI 73.760 | 2.69x |
| LiDAR full band, middle | 100K-point scene, 26.9K queries, cap=32 | CPU 56.523 | oneAPI 23.746 | 2.38x |
| LiDAR full band, far | 100K-point scene, 17.7K queries, cap=32 | CPU 35.148 | oneAPI 16.572 | 2.12x |
| LiDAR adaptive search pass | 100K queries, 3 range-band calls, cap=32 | CPU 261.645 | oneAPI 103.567 | 2.53x |
| Adaptive DBSCAN proxy | 100K points, min=8, cap=128 | CPU 634.433 | oneAPI 685.566 | 0.93x |
| Adaptive DBSCAN proxy | 250K points, min=8, cap=128 | CPU 2395.039 | oneAPI 2680.758 | 0.89x |
| Resident DBSCAN architecture | 100K points, min=8, cap=128 | CPU 630.000 | oneAPI 526.000 | 1.20x |
| Resident DBSCAN architecture | 250K points, min=8, cap=128 | CPU 2405.000 | oneAPI 2057.000 | 1.17x |
| Per-query-radius DBSCAN | 100K points, min=8, cap=128 | CPU 630.000 | oneAPI 540.000 | 1.17x |
| Per-query-radius DBSCAN | 250K points, min=8, cap=128 | CPU 2405.000 | oneAPI 2174.000 | 1.11x |
| DBSCAN cap sweep | 100K points, cap=32, 24.8 MiB | CPU 268.171 | oneAPI 63.736 | 4.21x |
| DBSCAN cap sweep | 100K points, cap=64, 49.2 MiB | CPU 438.041 | oneAPI 211.441 | 2.07x |
| DBSCAN cap sweep | 100K points, cap=128, 98.0 MiB | CPU 629.288 | oneAPI 528.002 | 1.19x |
| DBSCAN cap sweep | 100K points, cap=256, 195.7 MiB | CPU 810.160 | oneAPI 1145.943 | 0.71x |
| Changing-frame DBSCAN pipeline | 50K points/frame, min=8, cap=128 | CPU 204.699 | oneAPI 188.698 | 1.09x |
| Changing-frame DBSCAN pipeline | 100K points/frame, min=8, cap=128 | CPU 625.368 | oneAPI 526.271 | 1.19x |
| Changing-frame DBSCAN pipeline | 150K points/frame, min=8, cap=128 | CPU 1145.844 | oneAPI 1076.117 | 1.06x |
| Changing-frame DBSCAN pipeline | 200K points/frame, min=8, cap=128 | CPU 1860.047 | oneAPI 1569.684 | 1.18x |
| Changing-frame DBSCAN pipeline | 250K points/frame, min=8, cap=128 | CPU 2470.791 | oneAPI 2231.909 | 1.11x |

The reuse sweep's cycle time includes index construction, all query batches,
and teardown. At sixteen uses, construction contributes about 17 ms per oneAPI
cycle while resident search averages about 3.03 ms per batch, compared with
11.74 ms and 20.72 ms respectively on CPU.

In the isolated soak campaign, oneAPI improves average throughput and median
latency but has a worse p95. Its p99 is modestly better and its maximum observed
frame is less than half the CPU maximum. GPU build p50/p99 is 22.735/146.128 ms
and search p50/p99 is 78.387/267.615 ms, showing that both stages contribute to
the tail. Resident memory changes by -0.45 MiB on oneAPI and +6.12 MiB on CPU;
small negative RSS deltas reflect normal page reclamation, not deallocation
beyond the process baseline.

The LiDAR scene contains 55.4K near, 26.9K middle, and 17.7K far returns.
Average result counts are 32.0, 27.5, and 29.5 neighbors per query respectively,
so the workload exercises dense surface neighborhoods rather than a uniform
volume. Only the far 16K-query case crosses over on this platform. Near and
middle 16K batches approach parity, while 4K batches remain CPU-favored.
At 250K points and 32K queries, near and middle are approximately at parity and
far favors oneAPI by 1.37x. Querying every unique point moves all three bands
decisively into GPU-positive territory. The combined all-band search pass is
2.53x faster on oneAPI, but excludes index construction and DBSCAN cluster
expansion.

The adaptive DBSCAN proxy produces 16 identical canonical clusters and 1%
noise on both implementations. At 100K points, CPU/oneAPI search medians are
596.197/649.269 ms and host clustering is 39.297/42.392 ms. At 250K points,
search is 2297.673/2585.691 ms and clustering is 97.361/95.063 ms. The larger
128-neighbor result workload reverses the 32-neighbor search-only advantage:
result production dominates, and CPU is 1.08x faster at 100K and 1.12x faster
at 250K. This proxy uses a prebuilt index and does not include PCL conversion
or application-specific cluster filtering.

The resident DBSCAN track changes the architecture rather than the algorithm:
queries and fixed-capacity outputs persist in shared USM, one traversal writes
indices and row counts, temporary distances stay on device, and valid indices
are remapped there. Canonical cluster labels, core counts, and noise membership
remain identical. In the three-repetition comparison, total medians fall from
711 to 526 ms at 100K and from 2652 to 2057 ms at 250K relative to the ordinary
oneAPI path. Search medians fall from 676.913 to 484.843 ms and from 2559.440 to
1962.650 ms. The optimized path is therefore 1.20x and 1.17x faster than CPU on
the same GPU where the ordinary API was slower, demonstrating that data-flow
architecture itself determines the acceleration result.

Replacing the three homogeneous resident calls with one per-query-radius call
is workload-dependent. In the direct three-repetition comparison, the
per-query path improves the 100K median from 553 to 540 ms (2.4%) but increases
the 250K median from 2109 to 2174 ms (3.1%). Both produce identical canonical
clusters. On this integrated GPU, launch reduction narrowly wins at 100K while
mixed-radius traversal divergence outweighs it at 250K. Keep both scheduling
options available and select them from representative pipeline measurements.

The neighbor-cap sweep demonstrates that output policy is part of the
architecture, not merely a memory limit. Cap-hit rates at 32, 64, 128, and 256
are 82.855%, 71.849%, 45.084%, and 26.182%. Every tested cap produces the same
16 canonical clusters and 1,000 noise points as the 256-cap reference on this
scene, but that stability must not be generalized to other geometry. A row
equal to the cap indicates capacity pressure; it does not prove that additional
neighbors existed, and the 256-cap reference is itself bounded rather than an
unbounded ground truth.

Increasing the cap doubles fixed index/distance-scratch storage at each step
and shifts the performance balance. oneAPI wins by 4.21x at cap 32, 2.07x at
64, and 1.19x at 128, while CPU wins by 1.42x at 256. The selected production
cap should therefore be the smallest value that preserves downstream behavior
on representative scenes, with cap-hit rate monitored as a warning signal.

The complete changing-frame DBSCAN pipeline includes the cost omitted by the
prebuilt-index tracks. Across isolated three-repetition runs, oneAPI is faster
at all five sizes. Absolute median savings are 16.001, 99.097, 69.727, 290.362,
and 238.882 ms from 50K through 250K. Savings therefore increase overall but
are not monotonic; per-point savings range from 0.320 to 1.452 microseconds.

A least-squares line over this measured range gives total-latency slopes of
11.5 microseconds/point for CPU and 10.3 microseconds/point for oneAPI, with
$R^2=0.991$ and $R^2=0.989$. Search shows the same separation at 11.0 versus
9.7 microseconds/point. The fitted savings slope is approximately
1.3 microseconds/point, but its lower $R^2=0.747$ reflects run-to-run and
workload-shape variation. The defensible conclusion is that the oneAPI
pipeline's cost grows more slowly over 50K-250K, not that every additional
point guarantees constant savings. oneAPI index construction remains slower,
while radius search dominates total latency. These synthetic frames isolate
changing index state without changing expected clusters; recorded sensor
replay remains necessary before assigning a product latency budget.

## Native Packages

Build the oneAPI targets before creating a package. The TGZ preset works on any
supported host and stages the same `/usr` layout used by native packages:

```sh
cmake --build --preset oneapi-latest --target flann_oneapi flann_oneapi_static --parallel 2
make package-tgz
```

Artifacts are written to `build/packages`. Use `make package-deb` on a host
with Debian packaging tools or `make package-rpm` on a host with RPM build
tools. Override `FLANN_PACKAGE_RELEASE` while configuring when publishing a new
packaging revision without changing the FLANN source version:

```sh
cmake --preset oneapi-latest -DFLANN_PACKAGE_RELEASE=2
```

Packaging produces separate runtime and development artifacts. They contain
only `libflann_oneapi`, DPCPP headers, the `flann-oneapi` CMake package,
pkg-config metadata, and documentation; upstream FLANN supplies the common
headers and CPU libraries.

DEB output uses `libflann-oneapi1.9` and `libflann-oneapi-dev`; RPM output uses
`flann-oneapi` and `flann-oneapi-devel`. The development package pins stock
FLANN to the validated 1.9.x line and depends on its matching runtime package.

The Robotics SDK package should depend on these standalone packages rather
than own their files. Customers can install them directly and use the add-on
alongside stock FLANN without `Provides`, `Conflicts`, or `Replaces` metadata:

```cmake
find_package(flann-oneapi 1.9.2 EXACT CONFIG REQUIRED)
target_link_libraries(app PRIVATE flann_oneapi::flann_oneapi)
```

Application code includes
`<flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>` and uses
`flann::KDTreeOneAPI3dIndex`, `flann::KDTreeOneAPI3dIndexParams`, and
`flann::FLANN_INDEX_KDTREE_ONEAPI`. The original DPCPP class names remain as
the implementation ABI.

Applications may pass a native SYCL queue to control device selection, context,
profiling, and asynchronous error handling:

```cpp
sycl::queue queue{sycl::gpu_selector_v};
flann::KDTreeOneAPI3dIndex<flann::L2<float>> index(
  dataset, queue, flann::KDTreeOneAPI3dIndexParams{});
```

When no queue is supplied, the `device` index parameter selects a native SYCL
CPU or GPU queue. The library does not require DPCT compatibility headers.

Before publishing a DPCPP-only package, validate it against an independently
installed stock FLANN development package. Record the tested FLANN version
range and enforce it in both the DEB/RPM dependencies and the exported CMake
configuration. FLANN 1.9.2 is validated; do not relax that pin until the
downstream consumer and DPCPP tests pass against the additional version.

## VS Code and clangd

Use Intel's bundled clangd for IntelLLVM SYCL:

The tracked VS Code settings use Intel's clangd, disable the competing Microsoft
C/C++ IntelliSense engine, and point clangd at
`build/oneapi-latest/compile_commands.json`. The oneAPI configure preset exports
that database with the `icpx`, `-fsycl`, oneDPL, OpenMP, and project include
flags. It clears inherited `CPATH`, `CPLUS_INCLUDE_PATH`, and `C_INCLUDE_PATH`
while configuring so CMake records SDK include directories explicitly instead
of classifying them as compiler-implicit. The tracked `.clangd` supplies only
path-independent diagnostics and header parsing rules.

Run the `Configure FLANN oneAPI` task after changing CMake options or adding
sources, then restart clangd so it reloads the refreshed compilation database.
Build directories and user presets remain out of version control.