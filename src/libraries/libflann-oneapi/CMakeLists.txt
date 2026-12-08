cmake_minimum_required(VERSION 3.16)

if(WIN32)
    message("Windows OS, set Intel Compiler")
    set(CMAKE_GENERATOR_TOOLSET "Intel C++ Compiler 2023")
endif()

if(COMMAND cmake_policy)
    cmake_policy(SET CMP0003 NEW)
endif(COMMAND cmake_policy)

project(flann)
string(TOLOWER ${PROJECT_NAME} PROJECT_NAME_LOWER)

include(${PROJECT_SOURCE_DIR}/cmake/flann_utils.cmake)
set(FLANN_VERSION 1.9.2)
dissect_version()
get_os_info()

# detect if using the Clang compiler
if("${CMAKE_C_COMPILER_ID}" MATCHES "Clang")
    set(CMAKE_COMPILER_IS_CLANG 1)
endif()

if("${CMAKE_CXX_COMPILER_ID}" MATCHES "Clang")
    set(CMAKE_COMPILER_IS_CLANGXX 1)
endif()

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

# Add an "uninstall" target
configure_file("${PROJECT_SOURCE_DIR}/cmake/uninstall_target.cmake.in"
               "${PROJECT_BINARY_DIR}/uninstall_target.cmake" IMMEDIATE @ONLY)
add_custom_target(uninstall "${CMAKE_COMMAND}" -P "${PROJECT_BINARY_DIR}/uninstall_target.cmake")

# Set the build type.  Options are: Debug          : w/ debug symbols, w/o optimization Release :
# w/o debug symbols, w/ optimization RelWithDebInfo : w/ debug symbols, w/ optimization MinSizeRel :
# w/o debug symbols, w/ optimization, stripped binaries

if(NOT CMAKE_BUILD_TYPE)
    # set(CMAKE_BUILD_TYPE Release)
    set(CMAKE_BUILD_TYPE
        RelWithDebInfo
        CACHE STRING "Build type" FORCE)
    # set(CMAKE_BUILD_TYPE Debug)
endif()

# set the default path for built executables to the "bin" directory
set(EXECUTABLE_OUTPUT_PATH ${PROJECT_BINARY_DIR}/bin)
# set the default path for built libraries to the "lib" directory
set(LIBRARY_OUTPUT_PATH ${PROJECT_BINARY_DIR}/lib)
# set output path for tests
set(TEST_OUTPUT_PATH ${PROJECT_BINARY_DIR}/bin)

option(BUILD_C_BINDINGS "Build C bindings" OFF)
option(BUILD_PYTHON_BINDINGS "Build Python bindings" OFF)
option(BUILD_MATLAB_BINDINGS "Build Matlab bindings" OFF)
option(BUILD_CUDA_LIB "Build CUDA library" OFF)
option(BUILD_DPCPP_LIB "Build DPC++ library" OFF)
option(BUILD_EXAMPLES "Build examples" OFF)
option(BUILD_TESTS "Build tests" OFF)
option(BUILD_BENCHMARKS "Build CPU and oneAPI comparison benchmarks" OFF)
option(BUILD_DOC "Build documentation" ON)
option(USE_OPENMP "Use OpenMP multi-threading" ON)
option(USE_MPI "Use MPI" OFF)
option(ENABLE_COVERAGE "Enable LLVM source-based coverage instrumentation" OFF)

if(ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|IntelLLVM")
        message(FATAL_ERROR "ENABLE_COVERAGE requires a Clang-compatible compiler")
    endif()
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping)
    add_link_options(-fprofile-instr-generate -fcoverage-mapping)
endif()

set(NVCC_COMPILER_BINDIR
    ""
    CACHE
        PATH
        "Directory where nvcc should look for C++ compiler. This is passed to nvcc through the --compiler-bindir option."
)

if(NOT BUILD_C_BINDINGS)
    set(BUILD_PYTHON_BINDINGS OFF)
    set(BUILD_MATLAB_BINDINGS OFF)
endif()

# find python
if(BUILD_PYTHON_BINDINGS)
    find_package(PythonInterp)
    if(NOT PYTHON_EXECUTABLE)
        set(BUILD_PYTHON_BINDINGS OFF)
    endif()
endif()

if(BUILD_TESTS
   OR BUILD_EXAMPLES
   OR USE_MPI
   OR BUILD_BENCHMARKS)
    find_hdf5()
    if(NOT HDF5_FOUND)
        message(
            WARNING "hdf5 library not found, HDF5-backed tests and benchmarks will not be built")
    else()
        include_directories(${HDF5_INCLUDE_DIR})
    endif()
else()
    set(HDF5_FOUND OFF)
    set(HDF5_IS_PARALLEL OFF)
endif()

if(USE_MPI OR HDF5_IS_PARALLEL)
    find_package(MPI)
endif()
if(HDF5_IS_PARALLEL)
    if(NOT MPI_FOUND)
        message(
            WARNING
                "Found the parallel HDF5 library, but could not find the MPI library. Define the MPI_COMPILER variable to the path of your MPI compiler."
        )
    endif()
    # Parallel HDF5 needs to find the "mpi.h" header file
    include_directories(${MPI_INCLUDE_PATH})
endif()

if(USE_MPI)
    if(NOT MPI_FOUND)
        message(
            WARNING
                "Could not find an MPI library. Define the MPI_COMPILER variable to the path of your MPI compiler."
        )
        set(USE_MPI OFF)
    endif()

    if(NOT HDF5_IS_PARALLEL)
        message(WARNING "For MPI support the Parallel HDF5 library is required.")
        set(USE_MPI OFF)
    endif()
endif(USE_MPI)

if(USE_MPI AND HDF5_IS_PARALLEL)
    find_package(
        Boost
        COMPONENTS mpi system serialization thread
        REQUIRED)
    include_directories(${Boost_INCLUDE_DIRS})
    add_definitions("-DHAVE_MPI")
endif()

if(BUILD_TESTS)
    if(WIN32)
        # set(GTEST_ROOT "C:/Program Files (x86)/googletest-distribution")
        set(GTEST_ROOT $ENV{GTEST_ROOT})
    else()
        if(NOT DEFINED ENV{GTEST_ROOT})
            file(GLOB FLANN_STAGED_GTEST_ROOTS "${PROJECT_BINARY_DIR}/../deps/gtest-root-*/usr")
            list(LENGTH FLANN_STAGED_GTEST_ROOTS FLANN_STAGED_GTEST_ROOT_COUNT)
            if(FLANN_STAGED_GTEST_ROOT_COUNT EQUAL 1)
                list(PREPEND CMAKE_PREFIX_PATH "${FLANN_STAGED_GTEST_ROOTS}")
            endif()
        else()
            set(GTEST_ROOT $ENV{GTEST_ROOT})
        endif()
        find_package(GTest)
        if(NOT GTEST_FOUND)
            message(WARNING "gtest library not found, some tests will not be run")
        endif()
    endif()
endif()

if(USE_OPENMP)
    find_package(OpenMP)
    if(OPENMP_FOUND)
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${OpenMP_C_FLAGS}")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OpenMP_CXX_FLAGS}")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${OpenMP_EXE_LINKER_FLAGS}")
    else()
        message(WARNING "OpenMP NOT found")
    endif()
endif()

# CUDA support
if(BUILD_CUDA_LIB)
    find_package(CUDA)
    if(CUDA_FOUND)
        message(STATUS "CUDA found (include: ${CUDA_INCLUDE_DIRS}, lib: ${CUDA_LIBRARIES})")
        include_directories(${CUDA_INCLUDE_DIRS})
    else(CUDA_FOUND)
        message(STATUS "CUDA not found, CUDA library will not be built")
        set(BUILD_CUDA_LIB OFF)
    endif(CUDA_FOUND)
endif(BUILD_CUDA_LIB)

if(NOT WIN32)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LZ4 REQUIRED IMPORTED_TARGET liblz4)
    include_directories(${LZ4_INCLUDE_DIRS})
endif(NOT WIN32)

# set the C/C++ include path to the "include" directory
include_directories(BEFORE ${PROJECT_SOURCE_DIR}/src/cpp)

# require proper c++ add_definitions( "-Wall -ansi -pedantic" ) HDF5 uses long long which is not
# ansi
if(CMAKE_C_COMPILER_ID MATCHES "MSVC" OR CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
    # lots of warnings with cl.exe right now, use /W1
    add_definitions("/W1 -D_CRT_SECURE_NO_WARNINGS -D_SCL_SECURE_NO_WARNINGS /bigobj")
else()
    add_definitions("-Wall -Wno-unknown-pragmas -Wno-unused-function")
endif()

# install and export variables
set(config_install_dir "${FLANN_LIB_INSTALL_DIR}/cmake/${PROJECT_NAME}")
set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(version_config "${generated_dir}/flann-config-version.cmake")
set(project_config "${generated_dir}/flann-config.cmake")
set(targets_export_name "flann-targets")
set(namespace "flann::")
set(oneapi_config_install_dir "${FLANN_LIB_INSTALL_DIR}/cmake/flann-oneapi")
set(oneapi_version_config "${generated_dir}/flann-oneapi-config-version.cmake")
set(oneapi_project_config "${generated_dir}/flann-oneapi-config.cmake")
set(oneapi_targets_export_name "flann-oneapi-targets")
set(oneapi_namespace "flann_oneapi::")
set(FLANN_CONFIG_FIND_LZ4 OFF)
if(TARGET PkgConfig::LZ4)
    set(FLANN_CONFIG_FIND_LZ4 ON)
endif()
set(FLANN_CONFIG_FIND_TBB OFF)
set(FLANN_CONFIG_FIND_ONEDPL OFF)

add_subdirectory(cmake)
add_subdirectory(src)
if(BUILD_DPCPP_LIB)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/src/cpp/flann/algorithms/dpcpp")
endif()
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif(BUILD_TESTS)
if(BUILD_EXAMPLES)
    add_subdirectory(examples)
endif(BUILD_EXAMPLES)
if(BUILD_DOC)
    add_subdirectory(doc)
endif(BUILD_DOC)

# CMake configuration file creation Include module with fuction 'write_basic_package_version_file'
include(CMakePackageConfigHelpers)

# Configure 'flann-config-version.cmake' Note: FLANN_VERSION is used as a VERSION
write_basic_package_version_file(
    "${version_config}"
    VERSION ${FLANN_VERSION}
    COMPATIBILITY SameMajorVersion)

# Configure 'flann-config.cmake' Use variables: * targets_export_name * PROJECT_NAME
configure_package_config_file("cmake/Config.cmake.in" "${project_config}"
                              INSTALL_DESTINATION "${config_install_dir}")

# Config * <prefix>/lib/cmake/flann/flann-config.cmake *
# <prefix>/lib/cmake/flann/flann-config-version.cmake
install(FILES "${project_config}" "${version_config}" DESTINATION "${config_install_dir}")
# Config * <prefix>/lib/cmake/flann/flann-targets.cmake
install(
    EXPORT "${targets_export_name}"
    NAMESPACE "${namespace}"
    DESTINATION "${config_install_dir}")

if(BUILD_DPCPP_LIB)
    write_basic_package_version_file(
        "${oneapi_version_config}"
        VERSION ${FLANN_VERSION}
        COMPATIBILITY ExactVersion)
    configure_package_config_file("cmake/FlannOneAPIConfig.cmake.in" "${oneapi_project_config}"
                                  INSTALL_DESTINATION "${oneapi_config_install_dir}")
    install(
        FILES "${oneapi_project_config}" "${oneapi_version_config}"
        DESTINATION "${oneapi_config_install_dir}"
        COMPONENT oneapi_development)
    install(
        EXPORT "${oneapi_targets_export_name}"
        NAMESPACE "${oneapi_namespace}"
        DESTINATION "${oneapi_config_install_dir}"
        COMPONENT oneapi_development)
endif()

# for gtest
find_package(Threads REQUIRED)

if(BUILD_DPCPP_LIB AND BUILD_BENCHMARKS)
    find_package(benchmark CONFIG REQUIRED)
    set(flann_oneapi_benchmark_sources
        benchmark/benchmark_common.cpp
        benchmark/benchmark_main.cpp
        benchmark/build_benchmark.cpp
        benchmark/index_reuse_benchmark.cpp
        benchmark/lidar_benchmark.cpp
        benchmark/knn_benchmark.cpp
        benchmark/radius_benchmark.cpp
        benchmark/stream_benchmark.cpp)
    if(HDF5_FOUND)
        list(APPEND flann_oneapi_benchmark_sources benchmark/real_cloud_benchmark.cpp)
    endif()
    add_executable(flann_oneapi_benchmark ${flann_oneapi_benchmark_sources})
    target_link_libraries(flann_oneapi_benchmark PRIVATE benchmark::benchmark flann_oneapi
                                                         flann_cpp)
    if(HDF5_FOUND)
        target_include_directories(flann_oneapi_benchmark PRIVATE ${HDF5_INCLUDE_DIRS})
        target_link_libraries(flann_oneapi_benchmark PRIVATE ${HDF5_LIBRARIES})
        target_compile_definitions(
            flann_oneapi_benchmark
            PRIVATE FLANN_BENCHMARK_DATA_DIR="${PROJECT_SOURCE_DIR}/datasets")
    endif()

    add_executable(flann_oneapi_soak_benchmark benchmark/benchmark_common.cpp
                                               benchmark/soak_benchmark.cpp)
    target_link_libraries(flann_oneapi_soak_benchmark PRIVATE benchmark::benchmark flann_oneapi
                                                              flann_cpp)
endif()

include(cmake/Packaging.cmake)
include(CPack)

message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Building C bindings: ${BUILD_C_BINDINGS}")
message(STATUS "Building examples: ${BUILD_EXAMPLES}")
message(STATUS "Building tests: ${BUILD_TESTS}")
message(STATUS "Building documentation: ${BUILD_DOC}")
message(STATUS "Building python bindings: ${BUILD_PYTHON_BINDINGS}")
message(STATUS "Building matlab bindings: ${BUILD_MATLAB_BINDINGS}")
message(STATUS "Building CUDA library: ${BUILD_CUDA_LIB}")
message(STATUS "Building DPC++ library: ${BUILD_DPCPP_LIB}")
message(STATUS "Using OpenMP support: ${USE_OPENMP}")
message(STATUS "Using MPI support: ${USE_MPI}")
