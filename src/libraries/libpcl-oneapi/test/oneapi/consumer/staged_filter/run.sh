#!/usr/bin/env bash
set -euo pipefail

readonly script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly install_prefix="${PCL_ONEAPI_PREFIX:-/opt/intel/pcl/oneapi}"
readonly pcl_prefix="${PCL_PREFIX:-}"
readonly flann_oneapi_prefix="${FLANN_ONEAPI_PREFIX:-}"
readonly build_dir="${PCL_ONEAPI_CONSUMER_BUILD_DIR:-/tmp/pcl-oneapi-staged-filter-consumer}"

cmake -S "${script_dir}" -B "${build_dir}" \
  -DCMAKE_CXX_COMPILER="${CMAKE_CXX_COMPILER:-icpx}" \
  -DCMAKE_PREFIX_PATH="${install_prefix};${pcl_prefix};${flann_oneapi_prefix};${CMAKE_PREFIX_PATH:-}"
cmake --build "${build_dir}" --parallel 2
ctest --test-dir "${build_dir}" --output-on-failure