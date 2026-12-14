cmake_minimum_required(VERSION 3.22 FATAL_ERROR)

# When invoked with -DDLIO_PACKAGE_COMPONENTS=... (e.g. Coverity / Debian packaging),
# expose the `package` and `debian-build-deps` meta-targets delegating to PackageAll.cmake
# so dlio_core (icpx when oneAPI is enabled) and dlio_ros2 (standard g++) build with their
# respective toolchains and ROS_DISTRO settings.
if(DEFINED DLIO_PACKAGE_COMPONENTS AND NOT DLIO_PACKAGE_COMPONENTS STREQUAL "")
  project(dlio_debian_packages NONE)

  set(ROS_DISTRO "jazzy" CACHE STRING "ROS distribution to package")
  set(DLIO_PACKAGE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/packages"
      CACHE PATH "Directory for generated Debian packages")
  set(DLIO_PACKAGE_COMPONENTS "${DLIO_PACKAGE_COMPONENTS}"
      CACHE STRING "Comma- or semicolon-separated source directories to package")
  set(DLIO_PACKAGE_VERSION_SUFFIX ""
      CACHE STRING "Optional suffix appended to Debian package versions")
  set(DLIO_BUILD_DEPENDS_OUTPUT_DIR "${CMAKE_BINARY_DIR}/debian-build-deps"
      CACHE PATH "Directory for generated Debian build dependency control files")

  if(NOT DEFINED DLIO_WITH_ONEAPI)
    if(ROS_DISTRO STREQUAL "humble")
      set(DLIO_WITH_ONEAPI OFF CACHE BOOL "Build Intel oneAPI SYCL acceleration backend")
    else()
      set(DLIO_WITH_ONEAPI ON CACHE BOOL "Build Intel oneAPI SYCL acceleration backend")
    endif()
  endif()

  string(REPLACE ";" "," _dlio_pkg_components_csv "${DLIO_PACKAGE_COMPONENTS}")

  add_custom_target(package
    COMMAND ${CMAKE_COMMAND}
      -DROS_DISTRO=${ROS_DISTRO}
      -DDLIO_SOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DDLIO_BUILD_DIR=${CMAKE_BINARY_DIR}
      -DDLIO_PACKAGE_OUTPUT_DIR=${DLIO_PACKAGE_OUTPUT_DIR}
      -DDLIO_PACKAGE_COMPONENTS=${_dlio_pkg_components_csv}
      -DDLIO_PACKAGE_VERSION_SUFFIX=${DLIO_PACKAGE_VERSION_SUFFIX}
      -DDLIO_WITH_ONEAPI=${DLIO_WITH_ONEAPI}
      -P ${CMAKE_SOURCE_DIR}/cmake/PackageAll.cmake
    VERBATIM
    USES_TERMINAL
    COMMENT "Building native Debian packages for ${ROS_DISTRO}"
  )

  add_custom_target(debian-build-deps
    COMMAND ${CMAKE_COMMAND}
      -DROS_DISTRO=${ROS_DISTRO}
      -DDLIO_SOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DDLIO_BUILD_DEPENDS_OUTPUT_DIR=${DLIO_BUILD_DEPENDS_OUTPUT_DIR}
      -DDLIO_PACKAGE_COMPONENTS=${_dlio_pkg_components_csv}
      -DDLIO_WITH_ONEAPI=${DLIO_WITH_ONEAPI}
      -P ${CMAKE_SOURCE_DIR}/cmake/GenerateDebianBuildDepends.cmake
    VERBATIM
    USES_TERMINAL
    COMMENT "Generating Debian build dependency control files for ${ROS_DISTRO}"
  )

  return()
endif()

project(dlio_workspace VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DLIO_WITH_ONEAPI "Build Intel oneAPI SYCL acceleration backend" ON)
option(DLIO_BUILD_BENCHMARKS "Build CLI benchmark runner and Google Benchmark suite" ON)
option(DLIO_BUILD_TESTS "Build parity and library unit tests" ON)

# ---------------------------------------------------------------------------
# 1. Core Reusable C++17 Library (src/dlio_core)
# ---------------------------------------------------------------------------
add_subdirectory(src/dlio_core)

if(DLIO_BUILD_RPATH)
  list(APPEND CMAKE_BUILD_RPATH ${DLIO_BUILD_RPATH})
  list(REMOVE_DUPLICATES CMAKE_BUILD_RPATH)
endif()

# ---------------------------------------------------------------------------
# 2. Comparative CLI Trajectory Benchmark Runner & Google Benchmark Suite
# ---------------------------------------------------------------------------
if(DLIO_BUILD_BENCHMARKS AND DLIO_WITH_ONEAPI)
  find_package(benchmark QUIET)

  add_executable(dlio_runner
    benchmarks/dlio_runner.cc
  )
  target_compile_options(dlio_runner PRIVATE -O3 -fsycl -fsycl-unnamed-lambda)
  target_link_options(dlio_runner PRIVATE -fsycl)
  target_link_libraries(dlio_runner PRIVATE
    dlio_oneapi
    dlio_reference
  )

  if(benchmark_FOUND)
    add_executable(benchmark_dlio
      benchmarks/dlio_benchmarks.cc
    )
    target_compile_options(benchmark_dlio PRIVATE -O3 -fsycl -fsycl-unnamed-lambda)
    target_link_options(benchmark_dlio PRIVATE -fsycl)
    target_link_libraries(benchmark_dlio PRIVATE
      dlio_oneapi
      dlio_reference
      benchmark::benchmark
    )
  endif()
endif()

if(DLIO_BUILD_BENCHMARKS)
  add_executable(dlio_bag_replay
    benchmarks/dlio_bag_replay.cc
  )
  target_compile_options(dlio_bag_replay PRIVATE -O3)
  target_link_libraries(dlio_bag_replay PRIVATE
    dlio::dlio
  )
endif()

# ---------------------------------------------------------------------------
# 3. Parity, Public Library, PCL Adapter & GCC ABI Tests
# ---------------------------------------------------------------------------
if(DLIO_BUILD_TESTS)
  enable_testing()
  find_package(GTest QUIET)

  if(GTest_FOUND)
    if(DLIO_WITH_ONEAPI)
      add_executable(test_dlio_parity
        tests/test_dlio_parity.cc
      )
      target_compile_options(test_dlio_parity PRIVATE -O3 -fsycl -fsycl-unnamed-lambda)
      target_link_options(test_dlio_parity PRIVATE -fsycl)
      target_link_libraries(test_dlio_parity PRIVATE
        dlio_oneapi
        dlio_reference
        GTest::gtest
        GTest::gtest_main
      )
      add_test(NAME test_dlio_parity COMMAND test_dlio_parity)
    endif()

    add_executable(test_dlio_library
      tests/test_dlio_library.cc
    )
    target_compile_options(test_dlio_library PRIVATE -O3)
    target_link_libraries(test_dlio_library PRIVATE
      dlio::dlio
      GTest::gtest
      GTest::gtest_main
    )
    add_test(NAME test_dlio_library COMMAND test_dlio_library)

    find_package(Eigen3 REQUIRED)
    add_executable(test_dlio_pcl_adapter
      tests/test_pcl_adapter.cc
    )
    target_include_directories(test_dlio_pcl_adapter PRIVATE
      ${DLIO_PCL_INCLUDE_DIRS}
    )
    target_compile_options(test_dlio_pcl_adapter PRIVATE -O3)
    target_link_libraries(test_dlio_pcl_adapter PRIVATE
      dlio::dlio
      Eigen3::Eigen
      ${DLIO_PCL_COMMON_LIBRARIES}
      GTest::gtest
      GTest::gtest_main
    )
    add_test(NAME test_dlio_pcl_adapter COMMAND test_dlio_pcl_adapter)
  endif()

  add_test(
    NAME test_dlio_gcc_abi
    COMMAND ${CMAKE_COMMAND}
      -DDLIO_BUILD_DIR=${CMAKE_BINARY_DIR}
      -DDLIO_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gcc_abi_test.cmake
  )
endif()
