# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

function(generate_debian_build_depends output_control_file)
  set(packaging_cmake "${CMAKE_CURRENT_LIST_DIR}/Packaging.cmake")
  if(NOT EXISTS "${packaging_cmake}")
    message(FATAL_ERROR "Packaging.cmake not found: ${packaging_cmake}")
  endif()

  include("${packaging_cmake}")

  # Build-dependencies are the development dependencies plus core build utilities
  set(build_deps "cmake, ninja-build, pkg-config, g++, gfortran, liblz4-dev, libgtest-dev, ${FLANN_DEBIAN_DEVELOPMENT_DEPENDS}")

  get_filename_component(control_dir "${output_control_file}" DIRECTORY)
  file(MAKE_DIRECTORY "${control_dir}")

  file(WRITE "${output_control_file}"
    "Source: flann-oneapi-build-deps\n"
    "Section: misc\n"
    "Priority: optional\n"
    "Maintainer: ${FLANN_PACKAGE_CONTACT}\n"
    "Standards-Version: 4.7.0\n"
    "Build-Depends: ${build_deps}\n"
    "\n"
    "Package: flann-oneapi-build-deps\n"
    "Architecture: all\n"
    "Description: Build dependencies for flann-oneapi\n"
  )
  message(STATUS "Generated ${output_control_file}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
  if(NOT DEFINED OUTPUT_CONTROL_FILE OR OUTPUT_CONTROL_FILE STREQUAL "")
    set(OUTPUT_CONTROL_FILE "${CMAKE_BINARY_DIR}/debian-build-deps/control")
  endif()
  generate_debian_build_depends("${OUTPUT_CONTROL_FILE}")
endif()
