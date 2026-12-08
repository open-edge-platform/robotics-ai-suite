SHELL := /bin/bash
.DEFAULT_GOAL := standalone

ONEAPI_SET_VARS ?= /opt/intel/oneapi/setvars.sh
FULL_BUILD_PRESET ?= oneapi-full-2026.1
TEST_PRESET ?= oneapi-full-pr
DEVICE_SELECTOR ?= opencl:cpu
STANDALONE_BUILD_DIR ?= build/oneapi-extension-2026.1
FULL_BUILD_DIR ?= build/oneapi-full-2026.1
TEST_BUILD_DIR ?= build/oneapi-tests-2026.1
E2E_BUILD_DIR ?= build/consumer-verification
STAGED_CONSUMER_BUILD_DIR ?= build/oneapi-staged-consumer
RELEASE_BUILD_BENCHMARKS ?= ON
JOBS ?= $(shell nproc 2>/dev/null || echo 2)

ifneq ($(FLANN_ONEAPI_PREFIX),)
  override FLANN_ONEAPI_PREFIX := $(abspath $(FLANN_ONEAPI_PREFIX))
else ifneq ($(FLANN_ONEAPI_SOURCE_DIR),)
  override FLANN_ONEAPI_PREFIX := $(abspath $(FLANN_ONEAPI_SOURCE_DIR)/build/install)
endif
export FLANN_ONEAPI_PREFIX

ifneq ($(FLANN_ONEAPI_SOURCE_DIR),)
  override FLANN_ONEAPI_SOURCE_DIR := $(abspath $(FLANN_ONEAPI_SOURCE_DIR))
endif
export FLANN_ONEAPI_SOURCE_DIR

override PCL_PREFIX := $(abspath build/install)
export PCL_PREFIX

TMP_DIR ?= $(abspath $(STANDALONE_BUILD_DIR))/tmp
ONEAPI = set -eo pipefail; mkdir -p "$(TMP_DIR)"; export TMPDIR="$(TMP_DIR)"; source "$(ONEAPI_SET_VARS)" --force >/dev/null; set -u;

PROJECT_DEFINITION ?= $(CURDIR)/robotics-project.json
BUILD_DEPENDS_OUTPUT_DIR ?= $(CURDIR)/build/debian-build-deps
MISSING_BUILD_DEPENDENCIES_FILE ?= $(BUILD_DEPENDS_OUTPUT_DIR)/missing-dependencies.txt
DEB_PACKAGE_OUTPUT_DIR ?= $(CURDIR)/build/debian-packages/packages
RPM_BUILD_DEPENDS_OUTPUT_DIR ?= $(CURDIR)/build/rpm-build-deps
MISSING_RPM_BUILD_DEPENDENCIES_FILE ?= $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/missing-dependencies.txt
RPM_PACKAGE_OUTPUT_DIR ?= $(CURDIR)/build/packages/rpm
DNF_RETRIES ?= 5
DNF_RETRY_DELAY ?= 5
CI_PACKAGE_BUILD_DIR ?= $(CURDIR)/build/ci-package
PACKAGE_VERSION_SUFFIX ?=

ROS_DISTRO ?= jazzy
ifeq ($(ROS_DISTRO),humble)
  OS_CODENAME := jammy
else ifeq ($(ROS_DISTRO),lyrical)
  OS_CODENAME := resolute
else ifeq ($(ROS_DISTRO),trixie)
  OS_CODENAME := trixie
else ifeq ($(ROS_DISTRO),f44)
  OS_CODENAME := f44
else ifeq ($(ROS_DISTRO),f45)
  OS_CODENAME := f45
else
  OS_CODENAME := noble
endif

# Quality and linting files
QUALITY_ONEAPI_SOURCES := $(sort $(wildcard \
	oneapi/common/src/*.cpp oneapi/common/include/pcl/oneapi/*.h \
	oneapi/kdtree/src/*.cpp oneapi/kdtree/include/pcl/oneapi/kdtree/*.h \
	oneapi/search/src/*.cpp oneapi/search/include/pcl/oneapi/search/*.h \
	oneapi/filters/src/*.cpp oneapi/filters/include/pcl/oneapi/filters/*.h \
	oneapi/features/src/*.cpp oneapi/features/include/pcl/oneapi/features/*.h \
	oneapi/octree/src/*.cpp oneapi/octree/include/pcl/oneapi/octree/*.h \
	oneapi/registration/src/*.cpp oneapi/registration/include/pcl/oneapi/registration/*.h \
	oneapi/sample_consensus/src/*.cpp oneapi/sample_consensus/include/pcl/oneapi/sample_consensus/*.h \
	oneapi/segmentation/src/*.cpp oneapi/segmentation/include/pcl/oneapi/segmentation/*.h \
	oneapi/surface/src/*.cpp oneapi/surface/include/pcl/oneapi/surface/*.h \
	oneapi/surface_omp/src/*.cpp oneapi/surface_omp/include/pcl/oneapi/surface_omp/*.h \
	test/oneapi/common/*.cpp test/oneapi/kdtree/*.cpp test/oneapi/search/*.cpp \
	test/oneapi/filters/*.cpp test/oneapi/features/*.cpp test/oneapi/octree/*.cpp \
	test/oneapi/registration/*.cpp test/oneapi/sample_consensus/*.cpp \
	test/oneapi/segmentation/*.cpp test/oneapi/surface/*.cpp test/oneapi/surface_omp/*.cpp \
	test/oneapi/consumer/staged_filter/*.cpp))

QUALITY_CMAKE_SOURCES := \
	CMakeLists.txt \
	robotics-project.json \
	cmake/pcl_cpack.cmake \
	cmake/GenerateDebianBuildDepends.cmake \
	cmake/GenerateRpmBuildRequires.cmake \
	oneapi/CMakeLists.txt \
	oneapi/cmake/pcl_cpack.cmake \
	test/oneapi/CMakeLists.txt \
	test/oneapi/consumer/staged_filter/CMakeLists.txt

.PHONY: help standalone standalone-configure standalone-build standalone-install full full-configure full-build full-install test test-installed test-e2e release release-configure release-build release-install release-test release-consumer package package-deb package-rpm package-tgz benchmark benchmark-module benchmark-cpu benchmark-gpu fuzz debian-build-deps install-debian-build-deps check-build-deps rpm-build-deps install-rpm-build-deps check-rpm-build-deps verify-rpm-package-installation validate-project-definition ruff ruff-check ruff-format ruff-format-check yamllint cmake-lint whitespace-check lint format quality clean

help:
	@printf '%s\n' \
	  'PCL oneAPI extension workflow' \
	  '' \
	  '  make                 Configure and build the standalone extension' \
	  '  make standalone      Configure and build the standalone extension' \
	  '  make standalone-install  Install the standalone extension' \
	  '  make full            Configure and build the integrated PCL tree' \
	  '  make full-install    Install the integrated PCL tree' \
	  '  make test            Build and run the oneAPI unit test suite with JUnit output (CI entrypoint)' \
	  '  make test-installed  Build and run installed-extension oneAPI tests' \
	  '  make test-e2e        Build and run the staged consumer against system-installed packages' \
	  '  make release-build   Build and install full PCL and the standalone oneAPI extension' \
	  '  make release-test    Run integrated CTest and the staged external consumer suite' \
	  '  make package         Build the oneAPI Debian package using CPack' \
	  '  make package-rpm     Build the oneAPI Fedora-compatible RPM packages using CPack' \
	  '  make benchmark       Build and run comparative benchmarks' \
	  '  make fuzz            Run bounded oneAPI fuzzer smoke tests' \
	  '  make lint            Run local linters (ruff, yamllint, whitespace, project def)' \
	  '  make ruff            Run ruff linter and format checker via uv' \
	  '  make ruff-format     Auto-format Python code using ruff via uv' \
	  '  make yamllint        Lint YAML files via uv' \
	  '  make cmake-lint      Lint CMake files via uv' \
	  '  make clean           Clean the configured build' \
	  '' \
	  'Run make full-install before standalone builds; set FLANN_ONEAPI_PREFIX for flann-oneapi.' \
	  'Set FULL_BUILD_PRESET, TEST_PRESET, RELEASE_BUILD_BENCHMARKS, ONEAPI_SET_VARS, and JOBS to override the defaults.'

standalone: standalone-build

standalone-configure:
	@test -f "$(PCL_PREFIX)/share/pcl-1.15/PCLConfig.cmake" || { \
	  printf '%s\n' 'Local PCL is not installed; run make full-install first.' >&2; exit 1; }
	@$(ONEAPI) cmake --preset oneapi-2026.1 -DPCL_DIR="$(PCL_PREFIX)/share/pcl-1.15" -UPCL_ONEAPI_PCL_PREFIX

standalone-build: standalone-configure
	@$(ONEAPI) cmake --build $(STANDALONE_BUILD_DIR) --parallel $(JOBS)

standalone-install: standalone-build
	@$(ONEAPI) cmake --install $(STANDALONE_BUILD_DIR)

full: full-build

full-configure:
	@$(ONEAPI) cmake --preset $(FULL_BUILD_PRESET) -DBUILD_TESTS=OFF -DBUILD_global_tests=OFF

full-build: full-configure
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --parallel $(JOBS)

full-install: full-build
	@$(ONEAPI) cmake --install $(FULL_BUILD_DIR)

release: release-test

release-configure:
	@$(ONEAPI) cmake --preset $(FULL_BUILD_PRESET) \
	  -DBUILD_TESTS=ON \
	  -DBUILD_global_tests=ON \
	  -DBUILD_benchmarks=$(RELEASE_BUILD_BENCHMARKS) \
	  -DBUILD_apps=ON \
	  -DBUILD_tools=ON \
	  -DBUILD_examples=ON \
	  -DBUILD_tests_outofcore=OFF

release-build: release-configure
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --parallel $(JOBS)
	@$(ONEAPI) cmake --install $(FULL_BUILD_DIR)
	@$(ONEAPI) cmake --preset oneapi-2026.1 -DPCL_DIR="$(PCL_PREFIX)/share/pcl-1.15" -UPCL_ONEAPI_PCL_PREFIX
	@$(ONEAPI) cmake --build $(STANDALONE_BUILD_DIR) --parallel $(JOBS)
	@$(ONEAPI) cmake --install $(STANDALONE_BUILD_DIR)
	@rm -rf "$(STAGED_CONSUMER_BUILD_DIR)"
	@$(ONEAPI) cmake -S test/oneapi/consumer/staged_filter -B $(STAGED_CONSUMER_BUILD_DIR) -G Ninja \
	  -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx \
	  -DPCL_DIR="$(PCL_PREFIX)/share/pcl-1.15" \
	  -D"PCL-ONEAPI_DIR=$(abspath build/oneapi-install)/share/pcl-oneapi-1.15" \
	  -DCMAKE_PREFIX_PATH="$(abspath build/oneapi-install);$(PCL_PREFIX);$(FLANN_ONEAPI_PREFIX)"
	@$(ONEAPI) cmake --build $(STAGED_CONSUMER_BUILD_DIR) --parallel $(JOBS)

release-install: release-build

release-consumer: release-build
	@$(ONEAPI) ctest --test-dir $(STAGED_CONSUMER_BUILD_DIR) --output-on-failure

release-test: release-consumer
	@$(ONEAPI) ctest --test-dir $(FULL_BUILD_DIR) --output-on-failure

test:
	@$(ONEAPI) cmake --preset $(FULL_BUILD_PRESET) -DBUILD_TESTS=ON -DBUILD_global_tests=ON
	@$(ONEAPI) cmake --build --preset $(TEST_PRESET) --parallel $(JOBS)
	@mkdir -p $(FULL_BUILD_DIR)/Testing
	@$(ONEAPI) CTEST_OUTPUT_ON_FAILURE=1 ONEAPI_DEVICE_SELECTOR=$(DEVICE_SELECTOR) \
	  ctest --preset $(TEST_PRESET) --output-junit "$(CURDIR)/$(FULL_BUILD_DIR)/Testing/junit-results.xml"

# Builds the staged consumer against the system-installed packages (unlike
# `test-installed`, which installs the extension from source first).
test-e2e:
	@rm -rf $(E2E_BUILD_DIR)
	@$(ONEAPI) cmake -S test/oneapi/consumer/staged_filter -B $(E2E_BUILD_DIR) -G Ninja \
	  -DCMAKE_C_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icx \
	  -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx
	@$(ONEAPI) cmake --build $(E2E_BUILD_DIR) --parallel $(JOBS)
	@$(ONEAPI) ONEAPI_DEVICE_SELECTOR=$(DEVICE_SELECTOR) ctest --test-dir $(E2E_BUILD_DIR) --output-on-failure

test-installed: standalone-install
	@$(ONEAPI) cmake -S test/oneapi/consumer -B $(TEST_BUILD_DIR) -G Ninja \
	  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
	  -DCMAKE_C_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icx \
	  -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx \
	  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
	  -DPCL_DIR="$(PCL_PREFIX)/share/pcl-1.15" \
	  -D"PCL-ONEAPI_DIR=$(abspath build/oneapi-install)/share/pcl-oneapi-1.15" \
	  -DCMAKE_PREFIX_PATH="$(PCL_PREFIX);$(abspath build/oneapi-install);$(FLANN_ONEAPI_PREFIX)"
	@$(ONEAPI) cmake --build $(TEST_BUILD_DIR) --parallel $(JOBS)
	@$(ONEAPI) ONEAPI_DEVICE_SELECTOR=opencl:cpu \
	  LD_LIBRARY_PATH="$(abspath build/oneapi-install)/lib64:$(abspath build/oneapi-install)/lib:$(PCL_PREFIX)/lib64:$(PCL_PREFIX)/lib:$(FLANN_ONEAPI_PREFIX)/lib64:$(FLANN_ONEAPI_PREFIX)/lib:/opt/intel/oneapi/compiler/latest/lib:$$LD_LIBRARY_PATH" \
	  ctest --test-dir $(TEST_BUILD_DIR) --output-on-failure

configure: standalone-configure

build: standalone-build

install: standalone-install

CI_PACKAGE_CMAKE_ARGS = \
	  -DCMAKE_INSTALL_PREFIX=/usr \
	  -DCMAKE_SKIP_INSTALL_RPATH=ON \
	  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
	  -DCMAKE_C_FLAGS_RELWITHDEBINFO="-O2 -gline-tables-only -DNDEBUG" \
	  -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O2 -gline-tables-only -DNDEBUG" \
	  -DCMAKE_JOB_POOLS=link=2 \
	  -DCMAKE_JOB_POOL_LINK=link \
	  -DCMAKE_C_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icx \
	  -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx \
	  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
	  -DBUILD_ONEAPI=ON \
	  -DBUILD_oneapi_common=ON \
	  -DBUILD_oneapi_kdtree=ON \
	  -DBUILD_oneapi_search=ON \
	  -DBUILD_oneapi_features=ON \
	  -DBUILD_oneapi_filters=ON \
	  -DBUILD_oneapi_octree=ON \
	  -DBUILD_oneapi_registration=ON \
	  -DBUILD_oneapi_sample_consensus=ON \
	  -DBUILD_oneapi_segmentation=ON \
	  -DBUILD_oneapi_surface=ON \
	  -DBUILD_oneapi_surface_omp=ON \
	  -DBUILD_TESTS=OFF \
	  -DBUILD_apps=OFF \
	  -DBUILD_tools=OFF \
	  -DBUILD_examples=OFF \
	  -DBUILD_global_tests=OFF \
	  -DWITH_DOCS=OFF \
	  -DWITH_VTK=ON \
	  -DBUILD_visualization=ON \
	  -DPCL_ONLY_CORE_POINT_TYPES=OFF \
	  -DWITH_DPCPP=ON \
	  -DCMAKE_BYPASS_CXX_FLAGS_CHECK=ON

package: package-deb

package-deb:
	@rm -rf $(DEB_PACKAGE_OUTPUT_DIR)
	@mkdir -p $(CI_PACKAGE_BUILD_DIR) $(DEB_PACKAGE_OUTPUT_DIR)
	@$(ONEAPI) cmake -S . -B $(CI_PACKAGE_BUILD_DIR) -G Ninja \
	  $(CI_PACKAGE_CMAKE_ARGS) \
	  -DPCL_PACKAGE_VERSION_SUFFIX="$(PACKAGE_VERSION_SUFFIX)"
	@$(ONEAPI) cmake --build $(CI_PACKAGE_BUILD_DIR) --parallel $(JOBS)
	@$(ONEAPI) cpack --config $(CI_PACKAGE_BUILD_DIR)/CPackConfig.cmake -G DEB -B $(DEB_PACKAGE_OUTPUT_DIR)
	@rm -rf $(DEB_PACKAGE_OUTPUT_DIR)/_CPack_Packages

package-rpm:
	@rm -rf $(RPM_PACKAGE_OUTPUT_DIR)
	@mkdir -p $(CI_PACKAGE_BUILD_DIR) $(RPM_PACKAGE_OUTPUT_DIR)
	@$(ONEAPI) cmake -S . -B $(CI_PACKAGE_BUILD_DIR) -G Ninja \
	  $(CI_PACKAGE_CMAKE_ARGS) \
	  -DPCL_PACKAGE_VERSION_SUFFIX="$(PACKAGE_VERSION_SUFFIX)"
	@$(ONEAPI) cmake --build $(CI_PACKAGE_BUILD_DIR) --parallel $(JOBS)
	@$(ONEAPI) cpack --config $(CI_PACKAGE_BUILD_DIR)/CPackConfig.cmake -G RPM -B $(RPM_PACKAGE_OUTPUT_DIR)
	@rm -rf $(RPM_PACKAGE_OUTPUT_DIR)/_CPack_Packages

package-tgz: release-build
	@mkdir -p build/packages/tgz
	@$(ONEAPI) cpack --config $(FULL_BUILD_DIR)/CPackConfig.cmake -G TGZ -B build/packages/tgz
	@rm -rf build/packages/tgz/_CPack_Packages

MODULE ?= kdtree

benchmark:
	@mkdir -p build/benchmarks
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --target run_benchmarks

benchmark-module:
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --target benchmark_oneapi_$(MODULE)
	@$(ONEAPI) ./$(FULL_BUILD_DIR)/benchmarks/benchmark_oneapi_$(MODULE)

benchmark-cpu:
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --target benchmark_oneapi_$(MODULE)
	@$(ONEAPI) ./$(FULL_BUILD_DIR)/benchmarks/benchmark_oneapi_$(MODULE) \
	  --benchmark_filter=".*(classical_cpu|classical_openmp|oneapi_cpu).*"

benchmark-gpu:
	@$(ONEAPI) cmake --build --preset $(FULL_BUILD_PRESET) --target benchmark_oneapi_$(MODULE)
	@$(ONEAPI) ./$(FULL_BUILD_DIR)/benchmarks/benchmark_oneapi_$(MODULE) \
	  --benchmark_filter=".*(classical_cpu|classical_openmp|oneapi_gpu).*"

fuzz:
	@$(ONEAPI) cmake --preset $(FULL_BUILD_PRESET) -DBUILD_TESTS=ON -DBUILD_global_tests=ON -DBUILD_oneapi_fuzzer=ON
	@$(ONEAPI) cmake --build $(FULL_BUILD_DIR) --target oneapi_fuzzer_kdtree oneapi_fuzzer_filter --parallel $(JOBS)
	@mkdir -p build/fuzz-corpus
	@echo "Running PCL oneAPI fuzzer smoke tests..."
	@$(ONEAPI) ./$(FULL_BUILD_DIR)/test/oneapi/fuzzer/oneapi_fuzzer_kdtree -max_total_time=10 build/fuzz-corpus || true
	@$(ONEAPI) ./$(FULL_BUILD_DIR)/test/oneapi/fuzzer/oneapi_fuzzer_filter -max_total_time=10 build/fuzz-corpus || true

debian-build-deps:
	@mkdir -p $(BUILD_DEPENDS_OUTPUT_DIR)
	@cmake -DOUTPUT_CONTROL_FILE=$(BUILD_DEPENDS_OUTPUT_DIR)/control -P cmake/GenerateDebianBuildDepends.cmake

install-debian-build-deps: debian-build-deps
	@command -v mk-build-deps >/dev/null && command -v equivs-build >/dev/null && command -v dpkg-checkbuilddeps >/dev/null || { echo "Error: mk-build-deps, equivs-build, and dpkg-checkbuilddeps are required. Install devscripts, equivs, and dpkg-dev." >&2; exit 1; }
	@apt-get update
	@install_status=0; \
	mk-build-deps --install --remove \
		--tool 'apt-get --no-install-recommends --no-remove --yes' \
		$(BUILD_DEPENDS_OUTPUT_DIR)/control || install_status=1; \
	: > $(MISSING_BUILD_DEPENDENCIES_FILE); \
	if ! missing_dependencies="$$(dpkg-checkbuilddeps $(BUILD_DEPENDS_OUTPUT_DIR)/control 2>&1)"; then \
		printf '%s\n%s\n\n' "$(BUILD_DEPENDS_OUTPUT_DIR)/control" "$$missing_dependencies" >> $(MISSING_BUILD_DEPENDENCIES_FILE); \
	fi; \
	exit "$$install_status"
	@if [[ "$(OS_CODENAME)" == "jammy" ]]; then \
		echo "Patching Boost 1.74 numeric_conversion detail headers for modern Clang/icpx..."; \
		for boost_header in /usr/include/boost/numeric/conversion/detail/*_mixture.hpp; do \
			if [[ -f "$$boost_header" ]]; then \
				sed -i 's/mpl::integral_c/boost::integral_constant/g' "$$boost_header"; \
			fi; \
		done; \
	fi

check-build-deps: debian-build-deps
	@command -v dpkg-checkbuilddeps >/dev/null || { echo "Error: dpkg-checkbuilddeps is required." >&2; exit 1; }
	@dpkg-checkbuilddeps $(BUILD_DEPENDS_OUTPUT_DIR)/control

rpm-build-deps:
	@mkdir -p $(RPM_BUILD_DEPENDS_OUTPUT_DIR)
	@cmake -DOUTPUT_REQUIRES_FILE=$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/build-requires.txt -DOUTPUT_SPEC_FILE=$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/pcl-oneapi-build-deps.spec -P cmake/GenerateRpmBuildRequires.cmake

install-rpm-build-deps: rpm-build-deps
	@command -v dnf >/dev/null || { echo "Error: dnf is required." >&2; exit 1; }
	@mapfile -t reqs < $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/build-requires.txt; \
	dnf_opts=(); \
	if grep -qs '^\[oneAPI\]' /etc/yum.repos.d/*.repo; then \
		dnf_opts+=(--setopt=oneAPI.skip_if_unavailable=False); \
	fi; \
	install_status=1; \
	for ((attempt = 1; attempt <= $(DNF_RETRIES); attempt++)); do \
		if dnf "$${dnf_opts[@]}" install -y "$${reqs[@]}"; then \
			install_status=0; \
			break; \
		fi; \
		if (( attempt < $(DNF_RETRIES) )); then \
			echo "Warning: dnf install attempt $${attempt}/$(DNF_RETRIES) failed; cleaning cache and retrying in $(DNF_RETRY_DELAY)s..." >&2; \
			dnf clean all >/dev/null 2>&1 || true; \
			sleep $(DNF_RETRY_DELAY); \
		fi; \
	done; \
	: > $(MISSING_RPM_BUILD_DEPENDENCIES_FILE); \
	if ! command -v rpmbuild >/dev/null; then \
		printf '%s\n%s\n\n' "$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/pcl-oneapi-build-deps.spec" "rpmbuild: command not found" >> $(MISSING_RPM_BUILD_DEPENDENCIES_FILE); \
		exit 1; \
	fi; \
	if ! missing_dependencies="$$(rpmbuild -ba --nobuild --define '%source_date_epoch_from_changelog 0' $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/pcl-oneapi-build-deps.spec 2>&1)"; then \
		printf '%s\n%s\n\n' "$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/pcl-oneapi-build-deps.spec" "$$missing_dependencies" >> $(MISSING_RPM_BUILD_DEPENDENCIES_FILE); \
		install_status=1; \
	fi; \
	exit "$$install_status"

check-rpm-build-deps: rpm-build-deps
	@command -v rpmbuild >/dev/null || { echo "Error: rpmbuild is required." >&2; exit 1; }
	@rpmbuild -ba --nobuild --define '%source_date_epoch_from_changelog 0' $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/pcl-oneapi-build-deps.spec

verify-rpm-package-installation:
	@command -v rpm >/dev/null && command -v dnf >/dev/null || { echo "Error: rpm and dnf required." >&2; exit 1; }
	@dnf_opts=(); \
	if grep -qs '^\[oneAPI\]' /etc/yum.repos.d/*.repo; then \
		dnf_opts+=(--setopt=oneAPI.skip_if_unavailable=False); \
	fi; \
	for ((attempt = 1; attempt <= $(DNF_RETRIES); attempt++)); do \
		if dnf "$${dnf_opts[@]}" install -y $(RPM_PACKAGE_OUTPUT_DIR)/*.rpm; then \
			exit 0; \
		fi; \
		if (( attempt < $(DNF_RETRIES) )); then \
			echo "Warning: dnf install attempt $${attempt}/$(DNF_RETRIES) failed; cleaning cache and retrying in $(DNF_RETRY_DELAY)s..." >&2; \
			dnf clean all >/dev/null 2>&1 || true; \
			sleep $(DNF_RETRY_DELAY); \
		fi; \
	done; \
	exit 1

validate-project-definition:
	@python3 -c 'import json, pathlib, re; p = json.loads(pathlib.Path("$(PROJECT_DEFINITION)").read_text(encoding="utf-8")); assert p.get("format_version") == 1, "invalid format_version"; assert re.fullmatch(r"[a-z0-9][a-z0-9-]*", p.get("ci", {}).get("manifest_namespace", "")), "invalid manifest_namespace"; print("Project definition valid: " + p["ci"]["manifest_namespace"])'

# Local linting and formatting targets using uv
ruff: ruff-check ruff-format-check

ruff-check:
	@uv run --with ruff ruff check .

ruff-format:
	@uv run --with ruff ruff format .

ruff-format-check:
	@uv run --with ruff ruff format --check .

yamllint:
	@uv run --with yamllint yamllint -c .github/linters/yamllint.yml .github/

cmake-lint:
	@uv run --with cmake-format cmake-lint -c .cmake-lint.yaml CMakeLists.txt oneapi/CMakeLists.txt test/oneapi/CMakeLists.txt

format: ruff-format
	@clang-format -i $(QUALITY_ONEAPI_SOURCES)

format-check: ruff-format-check
	@clang-format --dry-run --Werror $(QUALITY_ONEAPI_SOURCES)

whitespace-check:
	@git diff --check

lint: ruff yamllint whitespace-check validate-project-definition

quality: lint format-check

clean:
	@rm -rf build