# CTest script that verifies:
# 1. `cmake --install` produces a clean CMake package without -fsycl / SYCL leakage
# 2. A standalone consumer compiled with GNU g++ (no -fsycl, no PCL) links and runs libdlio.so

if(NOT DEFINED DLIO_BUILD_DIR OR NOT DEFINED DLIO_SOURCE_DIR)
  message(FATAL_ERROR "DLIO_BUILD_DIR and DLIO_SOURCE_DIR must be defined")
endif()

find_program(GNU_GXX NAMES g++)
if(NOT GNU_GXX)
  message(STATUS "Skipping GCC ABI test: g++ not found on PATH")
  return()
endif()

set(STAGING_DIR "${DLIO_BUILD_DIR}/_gcc_abi_staging")
set(CONSUMER_BUILD_DIR "${DLIO_BUILD_DIR}/_gcc_abi_consumer_build")

file(REMOVE_RECURSE "${STAGING_DIR}" "${CONSUMER_BUILD_DIR}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${DLIO_BUILD_DIR}" --prefix "${STAGING_DIR}"
  RESULT_VARIABLE res
)
if(NOT res EQUAL 0)
  message(FATAL_ERROR "cmake --install failed with exit code ${res}")
endif()

# Verify exported dlioTargets.cmake has zero SYCL / PCL leakage
file(GLOB_RECURSE TARGETS_FILE "${STAGING_DIR}/**/dlioTargets.cmake")
if(NOT TARGETS_FILE)
  message(FATAL_ERROR "dlioTargets.cmake not found under ${STAGING_DIR}")
endif()
list(GET TARGETS_FILE 0 TARGETS_FILE_PATH)
file(READ "${TARGETS_FILE_PATH}" TARGETS_CONTENT)
if(TARGETS_CONTENT MATCHES "-fsycl|pcl_oneapi|libsycl")
  message(FATAL_ERROR "SYCL/PCL-ONEAPI leaked into exported ${TARGETS_FILE_PATH}")
endif()

# Configure consumer using pure GNU g++
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    -S "${DLIO_SOURCE_DIR}/tests/gcc_abi_consumer"
    -B "${CONSUMER_BUILD_DIR}"
    "-DCMAKE_CXX_COMPILER=${GNU_GXX}"
    "-DCMAKE_PREFIX_PATH=${STAGING_DIR}"
  RESULT_VARIABLE res
)
if(NOT res EQUAL 0)
  message(FATAL_ERROR "GCC consumer CMake configure failed with exit code ${res}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD_DIR}"
  RESULT_VARIABLE res
)
if(NOT res EQUAL 0)
  message(FATAL_ERROR "GCC consumer build failed with exit code ${res}")
endif()

# Run the pure-GCC binary with LD_LIBRARY_PATH stripped so we verify RPATH & OpenMP isolation
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env --unset=LD_LIBRARY_PATH
    "${CONSUMER_BUILD_DIR}/dlio_gcc_abi_consumer"
  RESULT_VARIABLE res
)
if(NOT res EQUAL 0)
  message(FATAL_ERROR "GCC consumer execution failed with exit code ${res}")
endif()

file(REMOVE_RECURSE "${STAGING_DIR}" "${CONSUMER_BUILD_DIR}")
