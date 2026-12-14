SHELL := /bin/bash
.DEFAULT_GOAL := help

ONEAPI_SET_VARS ?= /opt/intel/oneapi/setvars.sh
CLANG_TIDY ?= /opt/intel/oneapi/compiler/latest/bin/compiler/clang-tidy
BUILD_PRESET ?= oneapi-latest
EDITOR_PRESET ?= $(BUILD_PRESET)-editor
GPU_TEST_PRESET ?= $(BUILD_PRESET)-gpu
FUZZ_TEST_PRESET ?= $(BUILD_PRESET)-fuzzer
BENCHMARK_PRESET ?= $(BUILD_PRESET)-benchmark
COVERAGE_PRESET ?= $(BUILD_PRESET)-coverage
BUILD_DIR ?= build/$(BUILD_PRESET)
EDITOR_BUILD_DIR ?= build/$(EDITOR_PRESET)
COVERAGE_DIR ?= build/$(COVERAGE_PRESET)
INSTALL_DIR ?= build/install
JOBS ?= 2
DEVICE_SELECTOR ?= level_zero:gpu
PROJECT_DEFINITION ?= $(CURDIR)/robotics-project.json
PACKAGE_RELEASE ?= 5
PACKAGE_VERSION_SUFFIX ?=
DEB_PACKAGE_OUTPUT_DIR ?= $(CURDIR)/build/debian-packages/packages
RPM_PACKAGE_OUTPUT_DIR ?= $(CURDIR)/build/packages/rpm
UBUNTU_VERSIONS ?= 22.04 24.04 26.04
UBUNTU_IMAGE_22_04 ?= ubuntu:22.04@sha256:076e7bf82319619f28dd0aa9c02ab34b055ad37100395b4f49a2ffba04fb5e11
UBUNTU_IMAGE_24_04 ?= ubuntu:24.04@sha256:d78ab76437b1afc5f01e223d6bf0172763f404bb166441328845adbef44518cb
UBUNTU_IMAGE_26_04 ?= ubuntu:26.04@sha256:6a06111c3b0a8600feadb270aec771dc239bf407b25625f93f44ab00e11f4d3c
DEBIAN_VERSIONS ?= trixie
DEBIAN_IMAGE_trixie ?= debian:trixie@sha256:9c6e381421d0f48d1b8133e573f33c185ee16cbf505eda9c4a8a4791b25ea8a6
FEDORA_VERSIONS ?= 44 45
FEDORA_IMAGE_44 ?= fedora:44@sha256:15da97ed9aa94dd3d92c3925eb89520f6c80e07ea7ee24cba848d1f8b6912b3e
FEDORA_IMAGE_45 ?= fedora:45@sha256:a7d72ba2745b100a3351087472e5ee7b2450af7cf331e7673007e3817612839c

BUILD_DEPENDS_OUTPUT_DIR ?= $(CURDIR)/build/debian-build-deps
MISSING_BUILD_DEPENDENCIES_FILE ?= $(BUILD_DEPENDS_OUTPUT_DIR)/missing-dependencies.txt
DNF_RETRIES ?= 5
DNF_RETRY_DELAY ?= 5
RPM_BUILD_DEPENDS_OUTPUT_DIR ?= $(CURDIR)/build/rpm-build-deps
MISSING_RPM_BUILD_DEPENDENCIES_FILE ?= $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/missing-dependencies.txt

QUALITY_CPP_SOURCES := $(sort $(wildcard \
	benchmark/*.cpp benchmark/*.h \
	src/cpp/flann/algorithms/dpcpp/*.cpp src/cpp/flann/algorithms/dpcpp/*.dp.cpp \
	src/cpp/flann/algorithms/dpcpp/*.h src/cpp/flann/algorithms/dpcpp/*.hpp \
	test/*dp*.cpp test/*dp*.h))
QUALITY_TIDY_SOURCES := $(filter %.cpp %.dp.cpp,$(QUALITY_CPP_SOURCES))
QUALITY_CMAKE_SOURCES := \
	CMakeLists.txt \
	cmake/FlannOneAPIConfig.cmake.in \
	cmake/GenerateDebianBuildDepends.cmake \
	cmake/GenerateRpmBuildRequires.cmake \
	cmake/Packaging.cmake \
	cmake/flann_utils.cmake \
	cmake/run_oneapi_consumer_test.cmake \
	dev/oneapi-consumer/CMakeLists.txt \
	src/cpp/flann/algorithms/dpcpp/CMakeLists.txt \
	test/CMakeLists.txt
QUALITY_PYTHON_SOURCES := $(sort $(wildcard \
	.github/scripts/summarize_test_results.py \
	bin/collect_hardware_stats.py))
ACTIONLINT_CONFIG ?= .github/linters/actionlint.yml
YAMLLINT_CONFIG ?= .github/linters/.yaml-lint.yml
MARKDOWNLINT_CONFIG ?= .github/linters/.markdown-lint.yml
CPP_SOURCES ?= $(QUALITY_CPP_SOURCES)
CMAKE_SOURCES ?= $(QUALITY_CMAKE_SOURCES)
PYTHON_SOURCES ?= $(QUALITY_PYTHON_SOURCES)
ONEAPI = set -eo pipefail; source "$(ONEAPI_SET_VARS)" --force >/dev/null; set -u;

.PHONY: help configure configure-editor build install consumer test test-gpu test-e2e coverage fuzz benchmark soak profile package package-tgz package-deb package-rpm container-package container-package-ubuntu container-package-ubuntu-22.04 container-package-ubuntu-24.04 container-package-ubuntu-26.04 container-package-debian container-package-debian-trixie container-package-fedora container-package-fedora-44 container-package-fedora-45 container-validate-ubuntu container-validate-ubuntu-22.04 container-validate-ubuntu-24.04 container-validate-ubuntu-26.04 container-validate-debian container-validate-debian-trixie container-validate-fedora container-validate-fedora-44 container-validate-fedora-45 debian-build-deps install-debian-build-deps check-build-deps verify-package-installation rpm-build-deps install-rpm-build-deps check-rpm-build-deps verify-rpm-package-installation format format-check cmake-format cmake-format-check cmake-lint tidy whitespace-check license-check check tools-check lint lint-all lint-all-codebase lint-actionlint lint-githubactions lint-yaml lint-json lint-ruff lint-python lint-bash lint-markdown lint-clang-format lint-clang quality release-check validate-project-definition clean

help:
	@printf '%s\n' \
	  'FLANN oneAPI workflow' \
	  '' \
	  '  make configure        Configure the local oneAPI build' \
	  '  make build            Build shared and static oneAPI libraries' \
	  '  make install          Install into build/install' \
	  '  make consumer         Build and run installed-package consumers' \
	  '  make test             Run DPCPP tests' \
	  '  make test-gpu         Run DPCPP tests on Level Zero GPU' \
	  '  make test-e2e         Build and run consumers against system-installed packages' \
	  '  make coverage         Run DPCPP tests and report oneAPI source coverage' \
	  '  make fuzz             Run bounded DPCPP fuzz smoke test' \
	  '  make benchmark        Build and run the GPU benchmark suite' \
	  '  make soak             Run the GPU soak benchmark' \
	  '  make profile          Profile the oneAPI DBSCAN pipeline' \
	  '  make package          Build the Debian package locally' \
	  '  make package-tgz      Build the local TGZ packages' \
	  '  make package-deb      Build the local Debian packages' \
	  '  make package-rpm      Build the local Fedora-compatible RPM packages' \
	  '  make container-package Build packages in Ubuntu, Debian, and Fedora containers' \
	  '  make container-package-ubuntu Build Debian packages in Ubuntu containers ($(UBUNTU_VERSIONS))' \
	  '  make container-package-debian Build Debian packages in Debian containers ($(DEBIAN_VERSIONS))' \
	  '  make container-package-fedora Build RPM packages in Fedora containers ($(FEDORA_VERSIONS))' \
	  '  make lint             Run all local linters on tracked files' \
	  '  make check            Run local linters and REUSE license check' \
	  '  make quality          Run lint, whitespace, formatting, CMake lint, and clang-tidy checks' \
	  '  make release-check    Run quality, GPU tests, fuzzing, and packaged GPU validation' \
	  '  make format           Apply C/C++, CMake, Python, and Markdown formatting' \
	  '' \
	  'Set JOBS, ONEAPI_SET_VARS, DEVICE_SELECTOR, UBUNTU_VERSIONS, DEBIAN_VERSIONS, FEDORA_VERSIONS, and FLANN_SOAK_FRAMES as needed.'

configure:
	@$(ONEAPI) cmake --preset $(BUILD_PRESET) -DFLANN_PACKAGE_RELEASE="$(PACKAGE_RELEASE)$(PACKAGE_VERSION_SUFFIX)"

configure-editor:
	@$(ONEAPI) cmake --preset $(EDITOR_PRESET)

build: configure
	@$(ONEAPI) cmake --build --preset $(BUILD_PRESET) --target flann_oneapi flann_oneapi_static --parallel $(JOBS)

install: build
	@$(ONEAPI) cmake --install $(BUILD_DIR) --component oneapi_runtime
	@$(ONEAPI) cmake --install $(BUILD_DIR) --component oneapi_development

consumer: install
	@$(ONEAPI) cmake -S dev/oneapi-consumer -B build/oneapi-consumer -DCMAKE_PREFIX_PATH="$(CURDIR)/$(INSTALL_DIR)" -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx
	@$(ONEAPI) cmake --build build/oneapi-consumer --parallel $(JOBS)
	@$(ONEAPI) ./build/oneapi-consumer/flann-oneapi-consumer
	@$(ONEAPI) ./build/oneapi-consumer/flann-oneapi-consumer-static

test: configure
	@$(ONEAPI) cmake --build --preset $(BUILD_PRESET) --target flanntest_dp flann_oneapi flann_oneapi_static --parallel $(JOBS)
	@mkdir -p $(BUILD_DIR)/Testing
	@$(ONEAPI) ctest --preset $(BUILD_PRESET) --output-junit $(CURDIR)/$(BUILD_DIR)/Testing/junit-results.xml

test-gpu: configure
	@$(ONEAPI) cmake --build --preset $(BUILD_PRESET) --target flanntest_dp flann_oneapi flann_oneapi_static --parallel $(JOBS)
	@$(ONEAPI) ctest --preset $(GPU_TEST_PRESET)

# Builds the downstream consumer against the system-installed packages (unlike
# `consumer`, which installs from source first).
test-e2e:
	@$(ONEAPI) rm -rf build/consumer-verification
	@$(ONEAPI) cmake -S dev/oneapi-consumer -B build/consumer-verification -DCMAKE_CXX_COMPILER=/opt/intel/oneapi/compiler/latest/bin/icpx
	@$(ONEAPI) cmake --build build/consumer-verification --parallel $(JOBS)
	@$(ONEAPI) ./build/consumer-verification/flann-oneapi-consumer
	@$(ONEAPI) ./build/consumer-verification/flann-oneapi-consumer-static

coverage:
	@$(ONEAPI) cmake --preset $(COVERAGE_PRESET)
	@$(ONEAPI) cmake --build --preset $(COVERAGE_PRESET) --parallel $(JOBS)
	@mkdir -p $(COVERAGE_DIR)/coverage
	@find $(COVERAGE_DIR)/coverage -name '*.profraw' -delete
	@$(ONEAPI) LLVM_PROFILE_FILE="$(CURDIR)/$(COVERAGE_DIR)/coverage/%m.profraw" ctest --preset $(COVERAGE_PRESET)
	@llvm-profdata merge -sparse $(COVERAGE_DIR)/coverage/*.profraw -o $(COVERAGE_DIR)/flann.profdata
	@library=$$(find $(COVERAGE_DIR) -maxdepth 1 -type f -name 'libflann_oneapi.so.*' -print -quit); test -n "$$library"; llvm-cov report $(COVERAGE_DIR)/bin/flanntest_dp -object "$$library" -instr-profile=$(COVERAGE_DIR)/flann.profdata src/cpp/flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.dp.cpp

fuzz: configure
	@$(ONEAPI) cmake --build --preset $(BUILD_PRESET) --target fuzzertest_dp --parallel $(JOBS)
	@$(ONEAPI) ctest --preset $(FUZZ_TEST_PRESET)

benchmark:
	@$(ONEAPI) cmake --preset $(BENCHMARK_PRESET)
	@$(ONEAPI) cmake --build --preset $(BENCHMARK_PRESET) --parallel $(JOBS)
	@mkdir -p build/benchmarks
	@$(ONEAPI) ONEAPI_DEVICE_SELECTOR=$(DEVICE_SELECTOR) ./build/$(BENCHMARK_PRESET)/bin/flann_oneapi_benchmark --benchmark_out=build/benchmarks/flann-oneapi.json --benchmark_out_format=json

soak: benchmark
	@mkdir -p build/benchmarks
	@$(ONEAPI) FLANN_SOAK_FRAMES=$${FLANN_SOAK_FRAMES:-1000} ONEAPI_DEVICE_SELECTOR=$(DEVICE_SELECTOR) ./build/$(BENCHMARK_PRESET)/bin/flann_oneapi_soak_benchmark --benchmark_out=build/benchmarks/flann-oneapi-soak.json --benchmark_out_format=json

profile: benchmark
	@mkdir -p build/benchmarks/hardware
	@$(ONEAPI) impl=$${FLANN_TELEMETRY_IMPL:-oneapi}; points=$${FLANN_TELEMETRY_POINTS:-100000}; duration=$${FLANN_TELEMETRY_SECONDS:-10}; interval=$${FLANN_TELEMETRY_INTERVAL:-0.1}; python3 bin/collect_hardware_stats.py --output "build/benchmarks/hardware/$$impl-$$points-hardware.json" --qmassa-output "build/benchmarks/hardware/$$impl-$$points-qmassa.jsons" --interval "$$interval" -- env ONEAPI_DEVICE_SELECTOR=$(DEVICE_SELECTOR) ./build/$(BENCHMARK_PRESET)/bin/flann_oneapi_benchmark --benchmark_filter="^$$impl_lidar_dbscan_pipeline/$$points/real_time$$" --benchmark_min_time="$$duration" --benchmark_out="build/benchmarks/hardware/$$impl-$$points-benchmark.json" --benchmark_out_format=json

package: package-deb

package-tgz: build
	@mkdir -p build/packages/tgz
	@$(ONEAPI) cpack --config $(BUILD_DIR)/CPackConfig.cmake -G TGZ -B build/packages/tgz
	@rm -rf build/packages/tgz/_CPack_Packages

package-deb: build
	@mkdir -p $(DEB_PACKAGE_OUTPUT_DIR)
	@$(ONEAPI) cpack --config $(BUILD_DIR)/CPackConfig.cmake -G DEB -B $(DEB_PACKAGE_OUTPUT_DIR)
	@rm -rf $(DEB_PACKAGE_OUTPUT_DIR)/_CPack_Packages

package-rpm: build
	@mkdir -p $(RPM_PACKAGE_OUTPUT_DIR)
	@$(ONEAPI) cpack --config $(BUILD_DIR)/CPackConfig.cmake -G RPM -B $(RPM_PACKAGE_OUTPUT_DIR)
	@rm -rf $(RPM_PACKAGE_OUTPUT_DIR)/_CPack_Packages

CONTAINER_PACKAGE_UBUNTU_TARGETS := $(addprefix container-package-ubuntu-,$(UBUNTU_VERSIONS))
CONTAINER_VALIDATE_UBUNTU_TARGETS := $(addprefix container-validate-ubuntu-,$(UBUNTU_VERSIONS))
CONTAINER_PACKAGE_DEBIAN_TARGETS := $(addprefix container-package-debian-,$(DEBIAN_VERSIONS))
CONTAINER_VALIDATE_DEBIAN_TARGETS := $(addprefix container-validate-debian-,$(DEBIAN_VERSIONS))
CONTAINER_PACKAGE_FEDORA_TARGETS := $(addprefix container-package-fedora-,$(FEDORA_VERSIONS))
CONTAINER_VALIDATE_FEDORA_TARGETS := $(addprefix container-validate-fedora-,$(FEDORA_VERSIONS))

container-package: container-package-ubuntu container-package-debian container-package-fedora

container-package-ubuntu: $(CONTAINER_PACKAGE_UBUNTU_TARGETS)

$(CONTAINER_PACKAGE_UBUNTU_TARGETS): container-package-ubuntu-%:
	@image_var="UBUNTU_IMAGE_$$(printf '%s' '$*' | tr '.' '_')"; \
	image="$${!image_var:-ubuntu:$*}"; \
	mkdir -p "build/packages/ubuntu-$*"; \
	docker build --build-arg UBUNTU_IMAGE="$$image" --file containers/packaging/Dockerfile.ubuntu --target artifacts --output type=local,dest="build/packages/ubuntu-$*" .

container-package-debian: $(CONTAINER_PACKAGE_DEBIAN_TARGETS)

$(CONTAINER_PACKAGE_DEBIAN_TARGETS): container-package-debian-%:
	@image_var="DEBIAN_IMAGE_$$(printf '%s' '$*' | tr '.-' '__')"; \
	image="$${!image_var:-debian:$*}"; \
	mkdir -p "build/packages/debian-$*"; \
	docker build --build-arg UBUNTU_IMAGE="$$image" --file containers/packaging/Dockerfile.ubuntu --target artifacts --output type=local,dest="build/packages/debian-$*" .

container-package-fedora: $(CONTAINER_PACKAGE_FEDORA_TARGETS)

$(CONTAINER_PACKAGE_FEDORA_TARGETS): container-package-fedora-%:
	@image_var="FEDORA_IMAGE_$$(printf '%s' '$*' | tr '.' '_')"; \
	image="$${!image_var:-fedora:$*}"; \
	mkdir -p "build/packages/fedora-$*"; \
	docker build --build-arg FEDORA_IMAGE="$$image" --file containers/packaging/Dockerfile.fedora --target artifacts --output type=local,dest="build/packages/fedora-$*" .

container-validate-ubuntu: $(CONTAINER_VALIDATE_UBUNTU_TARGETS)

$(CONTAINER_VALIDATE_UBUNTU_TARGETS): container-validate-ubuntu-%:
	@image_var="UBUNTU_IMAGE_$$(printf '%s' '$*' | tr '.' '_')"; \
	image="$${!image_var:-ubuntu:$*}"; \
	docker build --build-arg UBUNTU_IMAGE="$$image" -t "flann-oneapi-validation:ubuntu-$*" --file containers/packaging/Dockerfile.ubuntu --target runtime .; \
	docker run --rm --device /dev/dri "flann-oneapi-validation:ubuntu-$*"

container-validate-debian: $(CONTAINER_VALIDATE_DEBIAN_TARGETS)

$(CONTAINER_VALIDATE_DEBIAN_TARGETS): container-validate-debian-%:
	@image_var="DEBIAN_IMAGE_$$(printf '%s' '$*' | tr '.-' '__')"; \
	image="$${!image_var:-debian:$*}"; \
	docker build --build-arg UBUNTU_IMAGE="$$image" -t "flann-oneapi-validation:debian-$*" --file containers/packaging/Dockerfile.ubuntu --target runtime .; \
	docker run --rm --device /dev/dri "flann-oneapi-validation:debian-$*"

container-validate-fedora: $(CONTAINER_VALIDATE_FEDORA_TARGETS)

$(CONTAINER_VALIDATE_FEDORA_TARGETS): container-validate-fedora-%:
	@image_var="FEDORA_IMAGE_$$(printf '%s' '$*' | tr '.' '_')"; \
	image="$${!image_var:-fedora:$*}"; \
	docker build --build-arg FEDORA_IMAGE="$$image" -t "flann-oneapi-validation:fedora-$*" --file containers/packaging/Dockerfile.fedora --target runtime .; \
	docker run --rm --device /dev/dri "flann-oneapi-validation:fedora-$*"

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

check-build-deps: debian-build-deps
	@command -v dpkg-checkbuilddeps >/dev/null || { echo "Error: dpkg-checkbuilddeps is required." >&2; exit 1; }
	@dpkg-checkbuilddeps $(BUILD_DEPENDS_OUTPUT_DIR)/control

verify-package-installation:
	@command -v dpkg >/dev/null && command -v apt-get >/dev/null || { echo "Error: dpkg and apt-get required." >&2; exit 1; }
	@apt-get update
	@apt-get install -y --no-install-recommends $(DEB_PACKAGE_OUTPUT_DIR)/*.deb

rpm-build-deps:
	@mkdir -p $(RPM_BUILD_DEPENDS_OUTPUT_DIR)
	@cmake -DOUTPUT_REQUIRES_FILE=$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/build-requires.txt -DOUTPUT_SPEC_FILE=$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/flann-oneapi-build-deps.spec -P cmake/GenerateRpmBuildRequires.cmake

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
		printf '%s\n%s\n\n' "$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/flann-oneapi-build-deps.spec" "rpmbuild: command not found" >> $(MISSING_RPM_BUILD_DEPENDENCIES_FILE); \
		exit 1; \
	fi; \
	if ! missing_dependencies="$$(rpmbuild -ba --nobuild --define '%source_date_epoch_from_changelog 0' $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/flann-oneapi-build-deps.spec 2>&1)"; then \
		printf '%s\n%s\n\n' "$(RPM_BUILD_DEPENDS_OUTPUT_DIR)/flann-oneapi-build-deps.spec" "$$missing_dependencies" >> $(MISSING_RPM_BUILD_DEPENDENCIES_FILE); \
		install_status=1; \
	fi; \
	exit "$$install_status"

check-rpm-build-deps: rpm-build-deps
	@command -v rpmbuild >/dev/null || { echo "Error: rpmbuild is required." >&2; exit 1; }
	@rpmbuild -ba --nobuild --define '%source_date_epoch_from_changelog 0' $(RPM_BUILD_DEPENDS_OUTPUT_DIR)/flann-oneapi-build-deps.spec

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

format:
	@clang-format -i $(QUALITY_CPP_SOURCES)
	@cmake-format -i $(QUALITY_CMAKE_SOURCES)
	@if [ -n "$(PYTHON_SOURCES)" ]; then \
		ruff check --fix $(PYTHON_SOURCES); \
		ruff format $(PYTHON_SOURCES); \
	fi
	@if [ -f "$(MARKDOWNLINT_CONFIG)" ]; then \
		git ls-files -z -- '*.md' | xargs -0 -r markdownlint-cli2 --config "$(MARKDOWNLINT_CONFIG)" --fix; \
	else \
		git ls-files -z -- '*.md' | xargs -0 -r markdownlint-cli2 --fix; \
	fi

format-check:
	@clang-format --dry-run --Werror $(CPP_SOURCES)

cmake-format:
	@cmake-format -i $(QUALITY_CMAKE_SOURCES)

cmake-format-check:
	@cmake-format --check $(CMAKE_SOURCES)

cmake-lint:
	@cmake-lint -c .cmake-lint.yaml $(CMAKE_SOURCES)

tidy: configure-editor
	@$(CLANG_TIDY) -p $(EDITOR_BUILD_DIR) $(QUALITY_TIDY_SOURCES) --quiet

whitespace-check:
	@git diff --check

license-check:
	@docker run --rm -v "$(CURDIR):/data" fsfe/reuse:5.0.2 lint

check: lint license-check

tools-check:
	@missing=0; \
	for tool in actionlint yamllint ruff shellcheck markdownlint-cli2 clang-format cmake-format cmake-lint ninja docker python3; do \
		if ! command -v "$$tool" >/dev/null; then \
			echo "Missing required tool: $$tool" >&2; \
			missing=1; \
		fi; \
	done; \
	exit "$$missing"

lint: lint-actionlint lint-yaml lint-json lint-ruff lint-bash lint-markdown lint-clang-format

lint-all lint-all-codebase: lint

lint-actionlint lint-githubactions:
	@workflows=$$(git ls-files -- '.github/workflows/*.yml' '.github/workflows/*.yaml'); \
	if [ -z "$$workflows" ]; then \
		echo "Skipping actionlint: no GitHub workflow files found."; \
		exit 0; \
	fi; \
	if [ -f "$(ACTIONLINT_CONFIG)" ]; then \
		actionlint -config-file "$(ACTIONLINT_CONFIG)" -ignore 'SC2016' $$workflows; \
	else \
		actionlint -ignore 'SC2016' $$workflows; \
	fi

lint-yaml:
	@if [ -f "$(YAMLLINT_CONFIG)" ]; then \
		git ls-files -z -- '*.yaml' '*.yml' | xargs -0 -r -n1 sh -c 'test ! -e "$$1" || yamllint -c "$(YAMLLINT_CONFIG)" "$$1"' sh; \
	else \
		git ls-files -z -- '*.yaml' '*.yml' | xargs -0 -r -n1 sh -c 'test ! -e "$$1" || yamllint "$$1"' sh; \
	fi

lint-json:
	git ls-files -z -- '*.json' | xargs -0 -r -n1 python3 -m json.tool >/dev/null

lint-ruff lint-python:
	@if [ -z "$(PYTHON_SOURCES)" ]; then \
		echo "Skipping ruff: no Python sources found."; \
		exit 0; \
	fi; \
	ruff check $(PYTHON_SOURCES)

lint-bash:
	git ls-files -z -- '*.sh' | xargs -0 -r shellcheck --severity=error

lint-markdown:
	@if [ -f "$(MARKDOWNLINT_CONFIG)" ]; then \
		git ls-files -z -- '*.md' | xargs -0 -r markdownlint-cli2 --config "$(MARKDOWNLINT_CONFIG)"; \
	else \
		git ls-files -z -- '*.md' | xargs -0 -r markdownlint-cli2; \
	fi

lint-clang-format lint-clang: format-check

validate-project-definition:
	@if [ ! -f "$(PROJECT_DEFINITION)" ]; then \
		echo "Skipping project definition validation: $(PROJECT_DEFINITION) not found."; \
		exit 0; \
	fi; \
	python3 -c 'import json, pathlib, re; p = json.loads(pathlib.Path("$(PROJECT_DEFINITION)").read_text(encoding="utf-8")); assert p.get("format_version") == 1, "invalid format_version"; assert re.fullmatch(r"[a-z0-9][a-z0-9-]*", p.get("ci", {}).get("manifest_namespace", "")), "invalid manifest_namespace"; print("Project definition valid: " + p["ci"]["manifest_namespace"])'

quality: lint whitespace-check format-check cmake-format-check cmake-lint tidy validate-project-definition

release-check: quality test-gpu fuzz container-package container-validate-ubuntu container-validate-debian container-validate-fedora

clean:
	@rm -rf build