# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

foreach(required_variable IN ITEMS ROS_DISTRO DLIO_SOURCE_DIR DLIO_BUILD_DIR DLIO_PACKAGE_OUTPUT_DIR DLIO_PACKAGE_COMPONENTS)
  if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
    message(FATAL_ERROR "${required_variable} is required")
  endif()
endforeach()

file(MAKE_DIRECTORY "${DLIO_PACKAGE_OUTPUT_DIR}")
set(package_stage_dir "${DLIO_BUILD_DIR}/staged-packages")
file(MAKE_DIRECTORY "${package_stage_dir}")
string(REPLACE "," ";" DLIO_CMAKE_PACKAGES "${DLIO_PACKAGE_COMPONENTS}")

set(core_compiler_args "")
if(DLIO_WITH_ONEAPI AND "$ENV{CXX}" STREQUAL "")
  find_program(oneapi_c_compiler NAMES icx PATHS /opt/intel/oneapi/compiler/latest/bin)
  find_program(oneapi_cxx_compiler NAMES icpx PATHS /opt/intel/oneapi/compiler/latest/bin)
  if(NOT oneapi_cxx_compiler)
    message(FATAL_ERROR "OneAPI packages require icpx; install intel-oneapi-dpcpp-cpp-2026.1 or set CXX")
  endif()
  set(core_compiler_args
    -DCMAKE_C_COMPILER=${oneapi_c_compiler}
    -DCMAKE_CXX_COMPILER=${oneapi_cxx_compiler}
  )
  # On distros where a newer GCC base dir exists without matching libstdc++-dev (e.g. Ubuntu 26.04),
  # explicitly point icpx at the newest GCC install dir that has libstdc++ headers.
  file(GLOB _cxx_header_dirs LIST_DIRECTORIES true "/usr/include/c++/[0-9]*")
  list(SORT _cxx_header_dirs ORDER DESCENDING)
  foreach(_hdr_dir IN LISTS _cxx_header_dirs)
    get_filename_component(_gcc_ver "${_hdr_dir}" NAME)
    if(EXISTS "${_hdr_dir}/iostream" AND EXISTS "/usr/lib/gcc/x86_64-linux-gnu/${_gcc_ver}")
      list(APPEND core_compiler_args
        "-DCMAKE_CXX_FLAGS=--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/${_gcc_ver}")
      break()
    endif()
  endforeach()
endif()

find_program(DLIO_NINJA_PROGRAM NAMES ninja)
if(DLIO_NINJA_PROGRAM)
  set(DLIO_CMAKE_GENERATOR_ARGS -G Ninja)
else()
  set(DLIO_CMAKE_GENERATOR_ARGS -G "Unix Makefiles")
endif()

foreach(package_name IN LISTS DLIO_CMAKE_PACKAGES)
  set(package_source_dir "${DLIO_SOURCE_DIR}/src/${package_name}")
  set(package_build_dir "${DLIO_BUILD_DIR}/${package_name}")
  if(NOT EXISTS "${package_source_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Package source directory not found: ${package_source_dir}")
  endif()

  message(STATUS "Packaging ${package_name}")

  # Compile dlio_core with icpx when DLIO_WITH_ONEAPI=ON; keep dlio_ros2 on standard GCC g++
  set(pkg_extra_args "")
  if(package_name STREQUAL "dlio_core")
    list(APPEND pkg_extra_args
      -DDLIO_WITH_ONEAPI=${DLIO_WITH_ONEAPI}
      ${core_compiler_args}
    )
  endif()

  execute_process(
    COMMAND "${CMAKE_COMMAND}" ${DLIO_CMAKE_GENERATOR_ARGS} -S "${package_source_dir}" -B "${package_build_dir}"
      -DCMAKE_BUILD_TYPE=Release
      -DROS_DISTRO=${ROS_DISTRO}
      -DBUILD_TESTING=OFF
      ${pkg_extra_args}
      -DCMAKE_PREFIX_PATH=${package_stage_dir}
      -DDLIO_STAGE_DIR=${package_stage_dir}
      -DDLIO_PACKAGE_VERSION_SUFFIX=${DLIO_PACKAGE_VERSION_SUFFIX}
    COMMAND_ERROR_IS_FATAL ANY
  )
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${package_build_dir}" --parallel
    COMMAND_ERROR_IS_FATAL ANY
  )
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${package_build_dir}" --prefix "${package_stage_dir}"
    COMMAND_ERROR_IS_FATAL ANY
  )
  execute_process(
    COMMAND cpack --config "${package_build_dir}/CPackConfig.cmake" -G DEB -B "${DLIO_PACKAGE_OUTPUT_DIR}"
    COMMAND_ERROR_IS_FATAL ANY
  )
endforeach()
