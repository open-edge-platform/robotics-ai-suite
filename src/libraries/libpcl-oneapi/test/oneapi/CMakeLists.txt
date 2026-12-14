set(CMAKE_CXX_COMPILER icpx)
set(CMAKE_CXX_STANDARD 17)
set(PCL_CXX_COMPILE_FEATURES cxx_std_17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(WIN32)
  set(CMAKE_CXX_FLAGS_RELEASE "-O3 /EHa /QxCORE-AVX2")
else()
  set(CMAKE_CXX_FLAGS_RELEASE "-O3")
endif()

# Temporary workaround to overcome oneTBB incompatible with GCC TBB interface
add_definitions("-D_GLIBCXX_USE_TBB_PAR_BACKEND=0")
add_definitions("-DPSTL_USE_PARALLEL_POLICIES=0")

if(WIN32)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/pcl_win_dir.cmake")
  set(CMAKE_GENERATOR_TOOLSET ${INTEL_CPP_COMPILER})
  include_directories(
  $ENV{ONEAPI_ROOT}/dpcpp-ct/latest/include
  $ENV{ONEAPI_ROOT}/dpl/latest/windows/include
  "C:\\Program Files (x86)\\flann\\include"
  set (CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
)
link_directories(
  $ENV{ONEAPI_ROOT}/tbb/latest/lib
)
endif()
# In case the user does not setup CMAKE_BUILD_TYPE, assume it's Release
if("${CMAKE_BUILD_TYPE}" STREQUAL "")
    set(CMAKE_BUILD_TYPE Release CACHE STRING "build type default to Release" FORCE)
endif()
    
# If PROJECT_NAME is defined, that means this file is included by the main PCL
# CMakeList.txt.
if(DEFINED PROJECT_NAME)
    set(SUBSYS_NAME oneAPI_Test)
    set(SUBSYS_DESC "Point cloud oneAPI libraries tests")
    set(SUBSYS_DEPS)

    string(APPEND CMAKE_CXX_FLAGS " -Wpedantic -Wno-pass-failed -Wno-unneeded-internal-declaration -Wno-gnu-anonymous-struct -Wno-nested-anon-types -Wno-extra-semi -fsycl -fsycl-unnamed-lambda -ferror-limit=1")
    # if(NOT (BUILD_GPU AND ONEAPI_FOUND))
    # TODO: Add something corresponding to CUDA_FOUND for ONEAPI in if() to make sure oneAPI tookit is installed before building oneAPI modules
    if(NOT (BUILD_ONEAPI))
      return()
    endif()
# If PROJECT_NAME is not defined, that means user runs cmake on this directly.
else()
    cmake_minimum_required(VERSION 3.10 FATAL_ERROR)

    if(POLICY CMP0074)
      # 1. Remove with 3.12.4.
      # 2. Remove search paths with *_ROOT since they will be automatically checked
      cmake_policy(SET CMP0074 NEW)
    endif()

    project(PCL-ONEAPI-TEST VERSION 1.15.1)
  enable_testing()
    set(CMAKE_CXX_FLAGS " -Wall -Wpedantic -Wno-unknown-pragmas -Wno-pass-failed -Wno-unneeded-internal-declaration -Wno-gnu-anonymous-struct -Wno-nested-anon-types -Wno-extra-semi -fsycl -fsycl-unnamed-lambda -ferror-limit=1")
    set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Modules/" ${CMAKE_MODULE_PATH})
    include("${PCL-ONEAPI-TEST_SOURCE_DIR}/cmake/pcl_targets.cmake")
    
    if(WIN32)
    set(PCL_ROOT "C:\\Program Files (x86)\\PCL")
    endif()
    find_package(PCL 1.15.1 REQUIRED)
    find_package(PCL-ONEAPI 1.15.1 REQUIRED)
    find_package(GTest CONFIG QUIET)
    if(GTest_FOUND)
      add_library(pcl_gtest INTERFACE)
      target_link_libraries(pcl_gtest INTERFACE GTest::gtest)
    else()
      find_package(GTestSource REQUIRED)
      add_library(pcl_gtest STATIC ${GTEST_SRC_DIR}/src/gtest-all.cc)
      target_include_directories(pcl_gtest PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    endif()
    find_package(Threads REQUIRED)

    if(NOT WIN32)
      find_package(yaml-cpp CONFIG QUIET)
    endif()
    if(yaml-cpp_FOUND)
      include_directories(${YAML_CPP_INCLUDE_DIRS})
      link_directories(${YAML_CPP_LIBRARIES})
    endif()
    include_directories(${PCL_INCLUDE_DIRS} ${PCL-ONEAPI_INCLUDE_DIRS})
    include_directories(SYSTEM ${CMAKE_CURRENT_SOURCE_DIR}/include)
    link_directories(${PCL_LIBRARY_DIRS} ${PCL-ONEAPI_LIBRARY_DIRS})
    add_definitions(${PCL_DEFINITIONS} ${PCL-ONEAPI_DEFINITIONS})
    if(WIN32)
    target_compile_definitions(pcl_gtest PRIVATE GTEST_HAS_SEH=0)
    endif()
endif()

if(CMAKE_COMPILER_IS_GNUCXX)
    string(REPLACE "-Wold-style-cast" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "-Wabi=11" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "-Wno-invalid-offsetof" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(APPEND CMAKE_CXX_FLAGS " -Wno-conversion -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function -Wno-unused-but-set-variable -Wno-tautological-constant-compare -Wno-unused-local-typedef")
    # allow deprecation warnings in Eigen(3.3.7)/Core, see here: https://gitlab.kitware.com/vtk/vtk/-/issues/17661
    string(APPEND CMAKE_CXX_FLAGS " -Wno-error=cpp")
    # allow maybe-uninitialized warnings from thrust library.
    string(APPEND CMAKE_CXX_FLAGS " -Wno-error=maybe-uninitialized")
endif()

function(PCL_ADD_PERFORMANCE_TEST _name)
  if(NOT BUILD_benchmarks)
    return()
  endif()

  set(options)
  set(oneValueArgs)
  set(multiValueArgs FILES ARGUMENTS LINK_WITH)
  cmake_parse_arguments(ARGS "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

  if(ARGS_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "Unknown arguments given to PCL_ADD_PERFORMANCE_TEST: ${ARGS_UNPARSED_ARGUMENTS}")
  endif()

  add_executable(${_name} ${ARGS_FILES})
  target_link_libraries(${_name} ${ARGS_LINK_WITH})
  set_target_properties(${_name} PROPERTIES FOLDER "Benchmarks")

  if(ARGS_ARGUMENTS AND MSVC)
    string(REPLACE ";" " " arguments_string "${ARGS_ARGUMENTS}")
    set_target_properties(${_name} PROPERTIES VS_DEBUGGER_COMMAND_ARGUMENTS "${arguments_string}")
  endif()
endfunction()

string(FIND ${CMAKE_CXX_FLAGS} "-march" loc)
if(${loc} EQUAL -1)
    add_definitions(-DBUILD_WITHOUT_NATIVE)
endif()

option(BUILD_ONEAPI_CONSUMER_TESTS "Build oneAPI consumer tests" OFF)
collect_subproject_directory_names("${CMAKE_CURRENT_SOURCE_DIR}" "CMakeLists.txt" PCL_ONEAPI_MODULE_TESTS_NAMES PCL_ONEAPI_MODULE_TESTS_DIRS)
if(NOT BUILD_ONEAPI_CONSUMER_TESTS)
  list(REMOVE_ITEM PCL_ONEAPI_MODULE_TESTS_DIRS consumer)
endif()
foreach(subdir ${PCL_ONEAPI_MODULE_TESTS_DIRS})
  add_subdirectory("${subdir}")
endforeach()
