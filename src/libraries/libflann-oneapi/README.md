# FLANN oneAPI Robotics

This repository is a customized FLANN 1.9.2 fork for native Intel oneAPI/SYCL
acceleration in robotics and point-cloud pipelines. It preserves the upstream
CPU implementation while maintaining a separate 3D oneAPI KD-tree, standalone
packages, downstream-consumer validation, and workload-focused benchmarks.

The oneAPI component is an add-on to stock FLANN rather than a replacement for
it. Its libraries, headers, CMake package, algorithm identity, and native
packages are named separately so applications such as PCL can use CPU FLANN and
the accelerated index in the same process.

## What This Fork Adds

- A native SYCL implementation exposed as
  `flann::KDTreeOneAPI3dIndex<Distance>` and identified by
  `flann::FLANN_INDEX_KDTREE_ONEAPI`.
- Caller-supplied `sycl::queue` support for explicit device, context, profiling,
  and asynchronous-error control.
- Shared and static libraries exported as `flann_oneapi::flann_oneapi` and
  `flann_oneapi::flann_oneapi_static`.
- Coexistence-safe DEB, RPM, and TGZ packages containing only the oneAPI add-on;
  stock FLANN continues to provide common headers and CPU libraries.
- Correctness tests, bounded fuzzing, an installed-package consumer, clean
  Ubuntu and Fedora package builders, and CPU-versus-GPU benchmarks for kNN,
  radius search, streaming frames, index reuse, LiDAR workloads, and DBSCAN.
- Native oneAPI 2026.1+ support without DPCT compatibility headers.

## Resident Radius Search

This fork adds the experimental `radiusSearchResident` API for repeated,
bounded radius searches in long-lived pipelines. The ordinary FLANN radius API
allocates and materializes flexible host containers on each call. The resident
API instead uses caller-owned USM buffers with a fixed maximum neighborhood:

- query, index, count, and distance-scratch storage persists across calls;
- one traversal writes fixed-stride indices and per-query valid counts;
- temporary distances remain implementation scratch and are not returned;
- result indices are remapped to original dataset indices on device; and
- either one radius for the batch or one radius per query may be supplied.

For row `r`, only the first `counts[r]` entries beginning at
`indices + r * max_neighbors` are valid. `max_neighbors` must be positive, all
matrix capacities must cover the active query count, and resident allocations
must be accessible from the queue used to construct the index. Radius values
follow the selected FLANN distance semantics; `flann::L2<float>` expects a
squared radius.

This API is useful when profiling shows that allocation, counting/scanning,
distance transfer, or nested-vector construction dominates traversal. It is
not automatically faster for every workload. In particular, one launch with
per-query radii trades lower dispatch overhead for more heterogeneous traversal
than grouping queries into uniform-radius batches. See the implementation and
validation guidance in [DEV_GUIDE.md](DEV_GUIDE.md).

## Build and Validate

`make` is the primary local workflow. It initializes the oneAPI environment
for each target and delegates configuration to the maintained CMake presets:

```sh
make install
make test-gpu
make consumer
```

Run `make help` for build, package, test, benchmark, profiling, formatting,
and lint targets. `make container-package` builds packages in clean Ubuntu and
Fedora containers when a local oneAPI toolchain is unavailable.

### Make Targets

| Target | Purpose |
| --- | --- |
| `make configure` | Configure the local oneAPI build preset. |
| `make configure-editor` | Configure the editor compilation database. |
| `make build` | Build shared and static oneAPI libraries. |
| `make install` | Build and install into `build/install`. |
| `make consumer` | Build and run installed shared and static package consumers. |
| `make test` | Run DPCPP unit tests and installed-package consumer integration tests. |
| `make test-gpu` | Run the DPCPP unit and consumer integration tests with the Level Zero GPU selector. |
| `make coverage` | Run instrumented DPCPP tests and report oneAPI implementation coverage. |
| `make fuzz` | Build and run the bounded DPCPP fuzz smoke test. |
| `make benchmark` | Build and run the CPU versus oneAPI benchmark suite. |
| `make soak` | Run the long-duration GPU stream benchmark. |
| `make profile` | Collect hardware telemetry for the DBSCAN pipeline. |
| `make package` | Build the Debian package locally. |
| `make package-tgz` | Build only the local TGZ package. |
| `make package-deb` | Build only the local DEB package. |
| `make package-rpm` | Build only the local RPM package. |
| `make container-package` | Build Ubuntu (22.04, 24.04, 26.04), Debian (Trixie), and Fedora (44, 45) packages in clean containers. |
| `make container-package-ubuntu` | Build Ubuntu DEB and TGZ artifacts across `UBUNTU_VERSIONS` (or `container-package-ubuntu-<ver>`). |
| `make container-package-debian` | Build Debian DEB and TGZ artifacts across `DEBIAN_VERSIONS` (or `container-package-debian-<ver>`). |
| `make container-package-fedora` | Build Fedora RPM artifacts across `FEDORA_VERSIONS` (or `container-package-fedora-<ver>`). |
| `make container-validate-ubuntu` | Run the Ubuntu packaged unit tests and consumers with `/dev/dri` across `UBUNTU_VERSIONS` (or `container-validate-ubuntu-<ver>`). |
| `make container-validate-debian` | Run the Debian packaged unit tests and consumers with `/dev/dri` across `DEBIAN_VERSIONS` (or `container-validate-debian-<ver>`). |
| `make container-validate-fedora` | Run the Fedora packaged unit tests and consumers with `/dev/dri` across `FEDORA_VERSIONS` (or `container-validate-fedora-<ver>`). |
| `make lint` | Run all local linters (`lint-actionlint`, `lint-yaml`, `lint-json`, `lint-ruff`, `lint-bash`, `lint-markdown`, `lint-clang-format`). |
| `make check` | Run local linters (`make lint`) and REUSE license checks (`make license-check`). |
| `make tools-check` | Verify locally installed developer and linting tools. |
| `make format` | Rewrite C/C++, CMake, Python, and Markdown files with project formatting rules. |
| `make format-check` | Check C/C++ formatting without modifying files. |
| `make cmake-format` | Rewrite CMake files with project formatting rules. |
| `make cmake-format-check` | Check CMake formatting without modifying files. |
| `make cmake-lint` | Run CMake lint checks. |
| `make tidy` | Run Clang-Tidy on DPCPP translation units. |
| `make whitespace-check` | Check the working-tree diff for whitespace errors. |
| `make quality` | Run all non-mutating quality checks. |
| `make release-check` | Run quality checks, GPU tests, fuzzing, and Ubuntu/Fedora packaged GPU validation. |
| `make clean` | Remove local build, install, consumer, and package output. |

Set `JOBS`, `ONEAPI_SET_VARS`, or `DEVICE_SELECTOR` to override the default
parallelism, oneAPI setup script, or selected SYCL device. Set
`FLANN_SOAK_FRAMES` to choose the soak benchmark duration.

`make coverage` writes raw profiles and `flann.profdata` to
`build/oneapi-latest-coverage`, then reports source coverage for the oneAPI
KD-tree implementation. It requires `llvm-profdata` and `llvm-cov` on `PATH`.

The GPU preset selects `level_zero:gpu` and fails rather than silently falling
back to a CPU device. Build prerequisites, CPU testing, fuzzing, benchmarks,
memory-ownership guidance, and package commands are documented in
[DEV_GUIDE.md](DEV_GUIDE.md).

`make package` requires the host's native packaging tools (`dpkg`/`dpkg-shlibdeps`
for DEB and `rpmbuild` for RPM). Use `make container-package` and
`make container-validate-ubuntu container-validate-fedora` for the reproducible
cross-distribution package check.

## Consume the Add-on

The default install prefix for the preset is `build/install`. A downstream
CMake project can consume either library independently of stock FLANN:

```cmake
find_package(flann-oneapi 1.9.2 EXACT CONFIG REQUIRED)
target_link_libraries(app PRIVATE flann_oneapi::flann_oneapi)
```

Use `flann_oneapi::flann_oneapi_static` for static linkage. The fixture under
`dev/oneapi-consumer` builds and runs against both targets and validates stock
CPU FLANN and oneAPI behavior in the same executable.

Native package names are `libflann-oneapi1.9` and `libflann-oneapi-dev` on
Debian-family systems, and `flann-oneapi` and `flann-oneapi-devel` on RPM-based
systems. Clean package build and runtime instructions are in
[containers/packaging/README.md](containers/packaging/README.md).

## Project Documentation

- [DEV_GUIDE.md](DEV_GUIDE.md): setup, APIs, tests, benchmarks, performance
  rationale, resident-memory patterns, packaging, and editor configuration.
- [ChangeLog](ChangeLog): upstream FLANN release history.

## Upstream README

The original FLANN README is retained below without modification for upstream
project context.

---

FLANN - Fast Library for Approximate Nearest Neighbors
======================================================

FLANN is a library for performing fast approximate nearest neighbor searches in high dimensional spaces. It contains a collection of algorithms we found to work best for nearest neighbor search and a system for automatically choosing the best algorithm and optimum parameters depending on the dataset.
FLANN is written in C++ and contains bindings for the following languages: C, MATLAB, Python, and Ruby.


Documentation
-------------

Check FLANN web page [here](http://www.cs.ubc.ca/research/flann).

Documentation on how to use the library can be found in the doc/manual.pdf file included in the release archives.

For Intel oneAPI DPCPP development, see [DEV_GUIDE.md](DEV_GUIDE.md).

More information and experimental results can be found in the following paper:

  * Marius Muja and David G. Lowe, "Fast Approximate Nearest Neighbors with Automatic Algorithm Configuration", in International Conference on Computer Vision Theory and Applications (VISAPP'09), 2009 [(PDF)](https://www.cs.ubc.ca/research/flann/uploads/FLANN/flann_visapp09.pdf) [(BibTex)](http://people.cs.ubc.ca/~mariusm/index.php/FLANN/BibTex)


Getting FLANN
-------------

If you want to try out the latest changes or contribute to FLANN, then it's recommended that you checkout the git source repository: `git clone git://github.com/mariusmuja/flann.git`

If you just want to browse the repository, you can do so by going [here](https://github.com/mariusmuja/flann).


Conditions of use
-----------------

FLANN is distributed under the terms of the [BSD License](https://github.com/mariusmuja/flann/blob/master/COPYING).

Bug reporting
-------------

Please report bugs or feature requests using [github's issue tracker](http://github.com/mariusmuja/flann/issues).
