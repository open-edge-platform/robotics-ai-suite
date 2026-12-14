cmake_minimum_required(VERSION 3.22 FATAL_ERROR)

project(dlio VERSION 1.0.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(DLIO_WITH_ONEAPI "Build Intel oneAPI SYCL acceleration backend" ON)

# Discover environment or sibling-repo prefixes for PCL / PCL-ONEAPI / FLANN-ONEAPI / oneAPI
set(_dlio_oneapi_root "$ENV{ONEAPI_ROOT}")
if(NOT _dlio_oneapi_root)
  set(_dlio_oneapi_root "/opt/intel/oneapi")
endif()

get_filename_component(_dlio_projects_root "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(DEFAULT_PCL_PREFIXES
  "$ENV{PCL_PREFIX}"
  "$ENV{PCL_ONEAPI_PREFIX}"
  "$ENV{FLANN_ONEAPI_PREFIX}"
  "${_dlio_projects_root}/pcl-oneapi-robotics/build/install"
  "${_dlio_projects_root}/pcl-oneapi-robotics/build/oneapi-install"
  "${_dlio_projects_root}/flann-oneapi-robotics/build/install"
  "${_dlio_projects_root}/libpcl-oneapi/build/install"
  "${_dlio_projects_root}/libpcl-oneapi/build/oneapi-install"
  "${_dlio_projects_root}/libflann-oneapi/build/install"
  "${_dlio_oneapi_root}/tbb/latest"
  "${_dlio_oneapi_root}/dpl/latest/lib/cmake/oneDPL"
  "${_dlio_oneapi_root}/compiler/latest")

foreach(prefix_candidate ${DEFAULT_PCL_PREFIXES})
  if(prefix_candidate AND EXISTS "${prefix_candidate}")
    list(APPEND CMAKE_PREFIX_PATH "${prefix_candidate}")
  endif()
endforeach()
list(REMOVE_DUPLICATES CMAKE_PREFIX_PATH)

find_package(Eigen3 REQUIRED)
find_package(OpenMP REQUIRED)
find_package(Threads REQUIRED)
find_package(TBB QUIET)

find_package(PCL CONFIG REQUIRED COMPONENTS
  common
  filters
  kdtree
  registration
  search
  surface)

if(DLIO_WITH_ONEAPI)
  set(_saved_req_flags "${CMAKE_REQUIRED_FLAGS}")
  set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -fsycl")
  find_package(PCL-ONEAPI CONFIG REQUIRED COMPONENTS
    oneapi_common
    oneapi_filters
    oneapi_kdtree)
  set(CMAKE_REQUIRED_FLAGS "${_saved_req_flags}")
  get_filename_component(oneapi_package_prefix "${PCL-ONEAPI_DIR}/../.." ABSOLUTE)
endif()

get_filename_component(pcl_package_prefix "${PCL_DIR}/../.." ABSOLUTE)

set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(_dlio_rpaths "$ORIGIN")
foreach(rpath_candidate
  "${_dlio_oneapi_root}/compiler/latest/lib"
  "${_dlio_oneapi_root}/tbb/latest/lib/intel64/gcc4.8"
  "${_dlio_oneapi_root}/umf/latest/lib"
  "${_dlio_oneapi_root}/tcm/latest/lib"
  "${oneapi_package_prefix}/lib"
  "${oneapi_package_prefix}/lib64"
  "${_dlio_projects_root}/flann-oneapi-robotics/build/install/lib64"
  "${_dlio_projects_root}/flann-oneapi-robotics/build/install/lib"
  "${_dlio_projects_root}/libflann-oneapi/build/install/lib64"
  "${_dlio_projects_root}/libflann-oneapi/build/install/lib"
  "${pcl_package_prefix}/lib"
  "${pcl_package_prefix}/lib64")
  if(rpath_candidate AND EXISTS "${rpath_candidate}")
    list(APPEND CMAKE_BUILD_RPATH "${rpath_candidate}")
    list(APPEND _dlio_rpaths "${rpath_candidate}")
  endif()
endforeach()
list(REMOVE_DUPLICATES CMAKE_BUILD_RPATH)
list(REMOVE_DUPLICATES _dlio_rpaths)
set(CMAKE_INSTALL_RPATH "${_dlio_rpaths}")

if(EXISTS "${_dlio_oneapi_root}/compiler/latest/lib")
  add_link_options(
    "-Wl,--disable-new-dtags"
    "-L${_dlio_oneapi_root}/compiler/latest/lib"
    "-Wl,-rpath-link,${_dlio_oneapi_root}/compiler/latest/lib")
endif()

# ---------------------------------------------------------------------------
# 1. Internal Reference CPU Core (NanoGICP + OdomCPU)
# ---------------------------------------------------------------------------
add_library(dlio_reference STATIC
  src/nano_gicp/nanoflann.cc
  src/nano_gicp/lsq_registration.cc
  src/nano_gicp/nano_gicp.cc
  src/dlio/odom_cpu.cc
)

target_include_directories(dlio_reference PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${PCL_INCLUDE_DIRS}
  ${EIGEN3_INCLUDE_DIR}
)

target_compile_options(dlio_reference PUBLIC
  -O3
  ${OpenMP_CXX_FLAGS}
)

target_link_libraries(dlio_reference PUBLIC
  ${PCL_LIBRARIES}
  OpenMP::OpenMP_CXX
  Threads::Threads
)

# ---------------------------------------------------------------------------
# 2. Internal oneAPI GPU/SYCL Core (NanoGICPOneAPI + OdomOneAPI)
# ---------------------------------------------------------------------------
if(DLIO_WITH_ONEAPI)
  add_library(dlio_oneapi STATIC
    src/nano_gicp/oneapi/nano_gicp_oneapi.cc
    src/dlio/oneapi/odom_oneapi.cc
  )

  target_include_directories(dlio_oneapi PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${PCL_INCLUDE_DIRS}
    ${PCL-ONEAPI_INCLUDE_DIRS}
    ${EIGEN3_INCLUDE_DIR}
  )

  target_compile_options(dlio_oneapi PUBLIC
    -O3
    -fsycl
    -fsycl-unnamed-lambda
    ${OpenMP_CXX_FLAGS}
  )

  target_link_options(dlio_oneapi PUBLIC
    -fsycl
    ${OpenMP_CXX_FLAGS}
  )

  target_link_libraries(dlio_oneapi PUBLIC
    dlio_reference
    ${PCL_LIBRARIES}
    ${PCL-ONEAPI_LIBRARIES}
    OpenMP::OpenMP_CXX
    Threads::Threads
  )

  if(TBB_FOUND)
    target_link_libraries(dlio_oneapi PUBLIC TBB::tbb)
  endif()
endif()

# ---------------------------------------------------------------------------
# 3. Public Reusable Shared Library (dlio::dlio)
#    Pure C++17 ABI: SYCL, PCL, PCL-ONEAPI, Boost, and Eigen stay PRIVATE so
#    standard GCC/Clang/ROS 2 consumers can link libdlio.so without -fsycl.
# ---------------------------------------------------------------------------
add_library(dlio SHARED
  src/dlio/odometry.cc
)
add_library(dlio::dlio ALIAS dlio)

set_target_properties(dlio PROPERTIES
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

target_compile_features(dlio PUBLIC cxx_std_17)

target_include_directories(dlio PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_definitions(dlio PRIVATE
  DLIO_BUILDING_SHARED
  $<$<BOOL:${DLIO_WITH_ONEAPI}>:DLIO_WITH_ONEAPI>
)

target_compile_options(dlio PRIVATE
  -O3
  $<$<BOOL:${DLIO_WITH_ONEAPI}>:-fsycl>
  $<$<BOOL:${DLIO_WITH_ONEAPI}>:-fsycl-unnamed-lambda>
)

target_link_options(dlio PRIVATE
  -Wl,--as-needed
  $<$<BOOL:${DLIO_WITH_ONEAPI}>:-fsycl>
)

target_link_libraries(dlio PRIVATE
  dlio_reference
  $<$<BOOL:${DLIO_WITH_ONEAPI}>:dlio_oneapi>
)

# Pre-bind Intel's libomptarget.so via libdlio's RPATH so transitive oneAPI libraries
# do not accidentally resolve to a system LLVM libomptarget.so / libomp.so when a
# downstream GCC/ROS 2 consumer runs without sourcing oneAPI setvars.sh.
if(DLIO_WITH_ONEAPI AND EXISTS "${_dlio_oneapi_root}/compiler/latest/lib/libomptarget.so")
  target_link_options(dlio PRIVATE
    "-Wl,--no-as-needed"
    "${_dlio_oneapi_root}/compiler/latest/lib/libomptarget.so"
    "-Wl,--as-needed"
  )
endif()

# Expose PCL_INCLUDE_DIRS / PCL_COMMON_LIBRARIES to parent repo tests when built as subdirectory
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(DLIO_PCL_INCLUDE_DIRS "${PCL_INCLUDE_DIRS}" PARENT_SCOPE)
  set(DLIO_PCL_COMMON_LIBRARIES "${PCL_COMMON_LIBRARIES}" PARENT_SCOPE)
  set(DLIO_EIGEN3_INCLUDE_DIR "${EIGEN3_INCLUDE_DIR}" PARENT_SCOPE)
  set(DLIO_BUILD_RPATH "${CMAKE_BUILD_RPATH}" PARENT_SCOPE)
endif()

# ---------------------------------------------------------------------------
# 4. Install & CMake Package Export (find_package(dlio CONFIG REQUIRED))
# ---------------------------------------------------------------------------
install(TARGETS dlio
  EXPORT dlioTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES
  include/dlio/types.hpp
  include/dlio/odometry.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/dlio
)

install(FILES
  include/dlio/adapters/pcl.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/dlio/adapters
)

install(EXPORT dlioTargets
  FILE dlioTargets.cmake
  NAMESPACE dlio::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dlio
)

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/dlioConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/dlioConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dlio
)

write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/dlioConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)

install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/dlioConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/dlioConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/dlio
)

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/dlio.pc.in
  ${CMAKE_CURRENT_BINARY_DIR}/dlio.pc
  @ONLY
)

install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/dlio.pc
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)

# ---------------------------------------------------------------------------
# 5. Optional Debian Packaging Metadata (used by make package / CI)
# ---------------------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake")
  set(_dlio_oneapi_runtime_deps "")
  if(DLIO_WITH_ONEAPI)
    set(_dlio_oneapi_runtime_deps
      "intel-oneapi-runtime-dpcpp-cpp"
      "libpcl-oneapi-common${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}"
      "libpcl-oneapi-filters${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}"
      "libpcl-oneapi-kdtree${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}")
  endif()

  include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/RosDebianPackage.cmake)
  configure_ros_debian_package_with_metadata(
    PACKAGE_NAME "libdlio-oneapi"
    INSTALL_PREFIX "/usr"
    DESCRIPTION "Reusable C++17 Direct LiDAR-Inertial Odometry (DLIO) library with Intel oneAPI SYCL acceleration"
    CONTACT "ECI Maintainer <eci-maintainer@intel.com>"
    BUILD_DEPENDS
      "build-essential"
      "cmake"
      "ninja-build"
      "g++"
      "intel-oneapi-dpcpp-cpp-2026.1"
      "intel-oneapi-compiler-dpcpp-cpp-2026.1"
      "libeigen3-dev"
      "libpcl-dev"
      "libpcl-oneapi-dev"
      "libflann-oneapi-dev"
      "libgtest-dev"
    DEPENDS
      ${_dlio_oneapi_runtime_deps}
  )
endif()
