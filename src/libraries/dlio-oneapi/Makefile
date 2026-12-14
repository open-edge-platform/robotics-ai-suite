SHELL := /bin/bash
ROOT_DIR := $(shell dirname $(realpath $(firstword $(MAKEFILE_LIST))))

ONEAPI_SET_VARS ?= /opt/intel/oneapi/setvars.sh
PRESET ?= oneapi-2026.1
BUILD_DIR ?= build
JOBS ?= 8

THREADS ?= 2
PIN_ARGS ?= --pin-cores

# ROS 2 / Debian Packaging Configuration (AMR CI compatible)
ROS_DISTRO ?=
PACKAGE_VERSION_SUFFIX ?=
PROJECT_DEFINITION ?= $(ROOT_DIR)/robotics-project.json
ifeq ($(ROS_DISTRO),humble)
WITH_ONEAPI ?= OFF
else
WITH_ONEAPI ?= ON
endif

PACKAGE_COMPONENTS := $(shell PROJECT_DEFINITION="$(PROJECT_DEFINITION)" ROOT_DIR="$(ROOT_DIR)" python3 -c 'import json, os, pathlib; project = json.loads(pathlib.Path(os.environ["PROJECT_DEFINITION"]).read_text(encoding="utf-8")); components = project.get("ci", {}).get("package_components", []); print(",".join(c["path"] for c in components))')
ROS_PACKAGES := $(shell PROJECT_DEFINITION="$(PROJECT_DEFINITION)" python3 -c 'import json, os, pathlib; project = json.loads(pathlib.Path(os.environ["PROJECT_DEFINITION"]).read_text(encoding="utf-8")); components = project.get("ci", {}).get("package_components", []); print(" ".join(c["ros_package"] for c in components if "ros_package" in c))')
PACKAGE_OUTPUT_DIR = $(ROOT_DIR)/build/debian-packages/packages
BUILD_DEPENDS_OUTPUT_DIR = $(ROOT_DIR)/build/debian-build-deps
MISSING_BUILD_DEPENDENCIES_FILE = $(BUILD_DEPENDS_OUTPUT_DIR)/missing-dependencies.txt

.PHONY: all configure build test benchmark run sweep sweep-capped clean package debian-build-deps install-debian-build-deps

all: build

configure:
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && cmake --preset $(PRESET)

build: configure
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && cmake --build $(BUILD_DIR) --parallel $(JOBS)

# When ROS_DISTRO is set and installed (e.g. AMR CI containers), build & test ROS packages via Colcon.
# Otherwise, build & run the standalone oneAPI C++ library and parity test suite.
test:
	@if [[ -n "$(ROS_DISTRO)" && -f "/opt/ros/$(ROS_DISTRO)/setup.bash" ]]; then \
		set -euo pipefail; \
		set +u && source "/opt/ros/$(ROS_DISTRO)/setup.bash" && set -u; \
		core_cmake_args=(-DCMAKE_BUILD_TYPE=Release -DDLIO_WITH_ONEAPI=$(WITH_ONEAPI)); \
		if [[ "$(WITH_ONEAPI)" == "ON" ]]; then \
			if [[ -f "$(ONEAPI_SET_VARS)" ]]; then \
				set +u && source "$(ONEAPI_SET_VARS)" >/dev/null 2>&1 && set -u; \
			fi; \
			icx_bin="$$(command -v icx || echo /opt/intel/oneapi/compiler/latest/bin/icx)"; \
			icpx_bin="$$(command -v icpx || echo /opt/intel/oneapi/compiler/latest/bin/icpx)"; \
			core_cmake_args+=(-DCMAKE_C_COMPILER="$$icx_bin" -DCMAKE_CXX_COMPILER="$$icpx_bin"); \
			for hdr_dir in $$(ls -1d /usr/include/c++/[0-9]* 2>/dev/null | sort -Vr); do \
				ver="$$(basename "$$hdr_dir")"; \
				if [[ -f "$$hdr_dir/iostream" && -d "/usr/lib/gcc/x86_64-linux-gnu/$$ver" ]]; then \
					core_cmake_args+=("-DCMAKE_CXX_FLAGS=--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/$$ver"); \
					break; \
				fi; \
			done; \
		fi; \
		colcon build --base-paths "$(ROOT_DIR)/src" --packages-select dlio --cmake-clean-cache \
			--cmake-args "$${core_cmake_args[@]}" --executor sequential --event-handlers console_direct+; \
		set +u && source "$(ROOT_DIR)/install/setup.bash" && set -u; \
		colcon build --base-paths "$(ROOT_DIR)/src" --packages-select dlio_ros2 --symlink-install --cmake-clean-cache \
			--cmake-args -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON --executor sequential --event-handlers console_direct+; \
		set +u && source "$(ROOT_DIR)/install/setup.bash" && set -u; \
		colcon test --base-paths "$(ROOT_DIR)/src" --packages-select dlio_ros2 --return-code-on-test-failure --executor sequential --event-handlers console_direct+; \
	else \
		$(MAKE) build && \
		source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && ctest --test-dir $(BUILD_DIR) --output-on-failure; \
	fi

debian-build-deps:
	@test -n "$(ROS_DISTRO)" || { echo "Error: ROS_DISTRO is required (e.g. ROS_DISTRO=jazzy make debian-build-deps)" >&2; exit 1; }
	rm -rf $(BUILD_DEPENDS_OUTPUT_DIR)
	cmake \
		-DROS_DISTRO=$(ROS_DISTRO) \
		-DDLIO_SOURCE_DIR=$(ROOT_DIR) \
		-DDLIO_WITH_ONEAPI=$(WITH_ONEAPI) \
		-DDLIO_PACKAGE_COMPONENTS="$(PACKAGE_COMPONENTS)" \
		-DDLIO_BUILD_DEPENDS_OUTPUT_DIR=$(BUILD_DEPENDS_OUTPUT_DIR) \
		-P $(ROOT_DIR)/cmake/GenerateDebianBuildDepends.cmake

install-debian-build-deps: debian-build-deps
	@command -v mk-build-deps >/dev/null && command -v equivs-build >/dev/null && command -v dpkg-checkbuilddeps >/dev/null || { echo "Error: mk-build-deps, equivs-build, and dpkg-checkbuilddeps are required. Install devscripts, equivs, and dpkg-dev." >&2; exit 1; }
	@apt-get update; \
	install_status=0; \
	for control_file in $(BUILD_DEPENDS_OUTPUT_DIR)/*/debian/control; do \
		mk-build-deps --install --remove \
			--tool 'apt-get --no-install-recommends --no-remove --yes' \
			"$$control_file" || install_status=1; \
	done; \
	: > $(MISSING_BUILD_DEPENDENCIES_FILE); \
	for control_file in $(BUILD_DEPENDS_OUTPUT_DIR)/*/debian/control; do \
		if missing_dependencies="$$(dpkg-checkbuilddeps "$$control_file" 2>&1)"; then \
			continue; \
		fi; \
		printf '%s\n%s\n\n' "$$control_file" "$$missing_dependencies" >> $(MISSING_BUILD_DEPENDENCIES_FILE); \
	done; \
	exit "$$install_status"

package:
	@test -n "$(ROS_DISTRO)" || { echo "Error: ROS_DISTRO is required (e.g. ROS_DISTRO=jazzy make package)" >&2; exit 1; }
	command -v ninja >/dev/null || { echo "Error: Ninja is required. Install ninja-build." >&2; exit 1; }
	rm -rf $(ROOT_DIR)/build/debian-packages
	set +u && source /opt/ros/$(ROS_DISTRO)/setup.bash && set -u && \
	cmake \
		-DROS_DISTRO=$(ROS_DISTRO) \
		-DDLIO_SOURCE_DIR=$(ROOT_DIR) \
		-DDLIO_BUILD_DIR=$(ROOT_DIR)/build/debian-packages \
		-DDLIO_PACKAGE_OUTPUT_DIR=$(PACKAGE_OUTPUT_DIR) \
		-DDLIO_PACKAGE_COMPONENTS="$(PACKAGE_COMPONENTS)" \
		-DDLIO_PACKAGE_VERSION_SUFFIX="$(PACKAGE_VERSION_SUFFIX)" \
		-DDLIO_WITH_ONEAPI=$(WITH_ONEAPI) \
		-P $(ROOT_DIR)/cmake/PackageAll.cmake

benchmark: build
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && ./$(BUILD_DIR)/benchmark_dlio

run: build
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && ./$(BUILD_DIR)/dlio_runner

sweep: build
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && ./$(BUILD_DIR)/dlio_runner --sweep

sweep-capped: build
	source $(ONEAPI_SET_VARS) >/dev/null 2>&1 && ./$(BUILD_DIR)/dlio_runner --sweep --max-threads $(THREADS) $(PIN_ARGS)

clean:
	rm -rf $(BUILD_DIR) install log
