# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

function(generate_debian_build_depends output_control_file)
  set(build_deps "cmake, ninja-build, pkg-config, g++, gfortran, libflann-dev, libflann-oneapi-dev, liblz4-dev, libgtest-dev, libboost-all-dev, libeigen3-dev, libqhull-dev, libusb-1.0-0-dev, libyaml-cpp-dev, libvtk9-dev, intel-oneapi-compiler-dpcpp-cpp, intel-oneapi-libdpstd-devel, intel-oneapi-tbb-devel")
  # VTK's exported GUISupportQt target needs Qt OpenGL, which libvtk9-dev does not pull in
  file(STRINGS /etc/os-release _codename REGEX "^VERSION_CODENAME=")
  if(_codename MATCHES "=(jammy|noble|trixie)$")
    string(APPEND build_deps ", libqt5opengl5-dev")
  else()
    string(APPEND build_deps ", qt6-base-dev")
  endif()

  get_filename_component(control_dir "${output_control_file}" DIRECTORY)
  file(MAKE_DIRECTORY "${control_dir}")

  file(WRITE "${output_control_file}"
    "Source: pcl-oneapi-build-deps\n"
    "Section: misc\n"
    "Priority: optional\n"
    "Maintainer: ECI Maintainer <eci.maintainer@intel.com>\n"
    "Standards-Version: 4.7.0\n"
    "Build-Depends: ${build_deps}\n"
    "\n"
    "Package: pcl-oneapi-build-deps\n"
    "Architecture: all\n"
    "Description: Build dependencies for libpcl-oneapi\n"
  )
  message(STATUS "Generated ${output_control_file}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
  if(NOT DEFINED OUTPUT_CONTROL_FILE OR OUTPUT_CONTROL_FILE STREQUAL "")
    set(OUTPUT_CONTROL_FILE "${CMAKE_BINARY_DIR}/debian-build-deps/control")
  endif()
  generate_debian_build_depends("${OUTPUT_CONTROL_FILE}")
endif()
