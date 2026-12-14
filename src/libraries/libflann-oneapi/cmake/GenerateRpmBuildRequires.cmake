# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

include_guard(GLOBAL)

function(generate_rpm_build_requires output_requires_file output_spec_file)
    set(packaging_cmake "${CMAKE_CURRENT_LIST_DIR}/Packaging.cmake")
    if(NOT EXISTS "${packaging_cmake}")
        message(FATAL_ERROR "Packaging.cmake not found: ${packaging_cmake}")
    endif()

    include("${packaging_cmake}")

    set(build_requires
        cmake
        ninja-build
        pkgconf-pkg-config
        gcc-c++
        gcc-gfortran
        lz4-devel
        gtest-devel
        rpm-build)

    string(REPLACE "," ";" devel_requires "${FLANN_RPM_DEVELOPMENT_REQUIRES}")
    foreach(req IN LISTS devel_requires)
        string(STRIP "${req}" req_stripped)
        if(NOT req_stripped STREQUAL "")
            list(APPEND build_requires "${req_stripped}")
        endif()
    endforeach()

    get_filename_component(requires_dir "${output_requires_file}" DIRECTORY)
    file(MAKE_DIRECTORY "${requires_dir}")

    string(JOIN "\n" requires_text ${build_requires})
    file(WRITE "${output_requires_file}" "${requires_text}\n")
    message(STATUS "Generated ${output_requires_file}")

    if(NOT output_spec_file STREQUAL "")
        get_filename_component(spec_dir "${output_spec_file}" DIRECTORY)
        file(MAKE_DIRECTORY "${spec_dir}")
        set(spec_build_requires "")
        foreach(req IN LISTS build_requires)
            string(APPEND spec_build_requires "BuildRequires: ${req}\n")
        endforeach()
        file(
            WRITE "${output_spec_file}"
            "Name: flann-oneapi-build-deps\n"
            "Version: 1.0\n"
            "Release: 1\n"
            "Summary: Build dependencies for flann-oneapi\n"
            "License: BSD-3-Clause\n"
            "${spec_build_requires}"
            "\n"
            "%description\n"
            "Build dependencies for flann-oneapi.\n")
        message(STATUS "Generated ${output_spec_file}")
    endif()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
    if(NOT DEFINED OUTPUT_REQUIRES_FILE OR OUTPUT_REQUIRES_FILE STREQUAL "")
        set(OUTPUT_REQUIRES_FILE "${CMAKE_BINARY_DIR}/rpm-build-deps/build-requires.txt")
    endif()
    if(NOT DEFINED OUTPUT_SPEC_FILE OR OUTPUT_SPEC_FILE STREQUAL "")
        get_filename_component(_rpm_deps_dir "${OUTPUT_REQUIRES_FILE}" DIRECTORY)
        set(OUTPUT_SPEC_FILE "${_rpm_deps_dir}/flann-oneapi-build-deps.spec")
    endif()
    generate_rpm_build_requires("${OUTPUT_REQUIRES_FILE}" "${OUTPUT_SPEC_FILE}")
endif()
