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
if(WIN32)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/pcl_win_dir.cmake")
  message("Windows OS, set Intel C++ Compiler ${INTEL_CPP_COMPILER}")
  # set(CMAKE_GENERATOR_TOOLSET ${INTEL_DPCPP_COMPILER})
  set(CMAKE_GENERATOR_TOOLSET ${INTEL_CPP_COMPILER})
  # set(CMAKE_C_COMPILER "icx")
  include_directories(
  $ENV{ONEAPI_ROOT}/dpcpp-ct/latest/include
  $ENV{ONEAPI_ROOT}/dpl/latest/windows/include
  set (CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
)
link_directories(
  $ENV{ONEAPI_ROOT}/tbb/latest/lib
)
endif()

# Temporary workaround to overcome oneTBB incompatible with GCC TBB interface
add_definitions("-D_GLIBCXX_USE_TBB_PAR_BACKEND=0")
add_definitions("-DPSTL_USE_PARALLEL_POLICIES=0")

set(PCL_ONEAPI_DEVICE_CODE_SPLIT "per_source" CACHE STRING "SYCL device-code split mode")
set_property(CACHE PCL_ONEAPI_DEVICE_CODE_SPLIT PROPERTY STRINGS per_kernel per_source off)

function(validate_oneapi_sycl_compiler)
  include(CheckCXXSourceCompiles)
  set(_pcl_oneapi_required_flags "${CMAKE_REQUIRED_FLAGS}")
  set(CMAKE_REQUIRED_FLAGS
      "${CMAKE_REQUIRED_FLAGS} -fsycl -fsycl-unnamed-lambda -fsycl-device-code-split=${PCL_ONEAPI_DEVICE_CODE_SPLIT}")
  check_cxx_source_compiles(
    "#include <sycl/sycl.hpp>
     int main() {
       sycl::queue queue;
       queue.wait();
       return 0;
     }"
    PCL_ONEAPI_SYCL_COMPILER_VALID)
  set(CMAKE_REQUIRED_FLAGS "${_pcl_oneapi_required_flags}")
  if(NOT PCL_ONEAPI_SYCL_COMPILER_VALID)
    message(FATAL_ERROR
      "BUILD_ONEAPI requires a compiler with SYCL support. Configure with Intel oneAPI icpx "
      "or another compiler that can compile and link with -fsycl.")
  endif()
endfunction()

macro(find_flann_oneapi_package)
  set(_flann_oneapi_hints)
  foreach(_prefix_var FLANN_ONEAPI_PREFIX FLANN_ONEAPI_DIR flann-oneapi_DIR)
    if(DEFINED ${_prefix_var} AND NOT "${${_prefix_var}}" STREQUAL "")
      get_filename_component(_abs_p "${${_prefix_var}}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
      list(APPEND _flann_oneapi_hints "${_abs_p}" "${_abs_p}/lib64/cmake/flann-oneapi" "${_abs_p}/lib/cmake/flann-oneapi" "${_abs_p}/cmake")
    endif()
    if(DEFINED ENV{${_prefix_var}} AND NOT "$ENV{${_prefix_var}}" STREQUAL "")
      get_filename_component(_abs_p "$ENV{${_prefix_var}}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
      list(APPEND _flann_oneapi_hints "${_abs_p}" "${_abs_p}/lib64/cmake/flann-oneapi" "${_abs_p}/lib/cmake/flann-oneapi" "${_abs_p}/cmake")
    endif()
  endforeach()
  foreach(_src_var FLANN_ONEAPI_SOURCE_DIR)
    if(DEFINED ${_src_var} AND NOT "${${_src_var}}" STREQUAL "")
      get_filename_component(_abs_src "${${_src_var}}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
      list(APPEND _flann_oneapi_hints
        "${_abs_src}/build/install"
        "${_abs_src}/build/install/lib/cmake/flann-oneapi"
        "${_abs_src}/install"
        "${_abs_src}/install/lib/cmake/flann-oneapi"
      )
    endif()
    if(DEFINED ENV{${_src_var}} AND NOT "$ENV{${_src_var}}" STREQUAL "")
      get_filename_component(_abs_src "$ENV{${_src_var}}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
      list(APPEND _flann_oneapi_hints
        "${_abs_src}/build/install"
        "${_abs_src}/build/install/lib/cmake/flann-oneapi"
        "${_abs_src}/install"
        "${_abs_src}/install/lib/cmake/flann-oneapi"
      )
    endif()
  endforeach()
  if(_flann_oneapi_hints)
    list(REMOVE_DUPLICATES _flann_oneapi_hints)
  endif()
  find_package(flann-oneapi 1.9.2 EXACT CONFIG HINTS ${_flann_oneapi_hints} REQUIRED)
  set(FLANN_ONEAPI_FOUND TRUE)
endmacro()

# If PROJECT_NAME is defined, that means this file is included by the main PCL
# CMakeList.txt.
if(DEFINED PROJECT_NAME)
    set(SUBSYS_NAME oneapi)
    set(SUBSYS_DESC "Point cloud oneAPI libraries")
    set(SUBSYS_DEPS)
    string(APPEND CMAKE_CXX_FLAGS " -Wall -Wpedantic -Wno-unknown-warning-option -Wno-option-ignored -Wno-pass-failed -Wno-unneeded-internal-declaration -Wno-unused-function -Wno-gnu-anonymous-struct -Wno-nested-anon-types -Wno-extra-semi -Wno-unused-local-typedef -fsycl -fsycl-unnamed-lambda -ferror-limit=1 -fsycl-device-code-split=${PCL_ONEAPI_DEVICE_CODE_SPLIT}")
    if (NOT CMAKE_BUILD_TYPE)
        message(STATUS "No build type selected, default to Release")
        set(CMAKE_BUILD_TYPE "Release" CACHE PATH "Build Type" FORCE)
    endif()
    option(BUILD_ONEAPI "Build the oneAPI-related subsystems" ${DEFAULT})


    # if(NOT (BUILD_GPU AND ONEAPI_FOUND))
    # TODO: Add something corresponding to CUDA_FOUND for ONEAPI in if() to make sure oneAPI tookit is installed before building oneAPI modules
    if(NOT (BUILD_ONEAPI))
      return()
    endif()

    validate_oneapi_sycl_compiler()
    find_flann_oneapi_package()

    collect_subproject_directory_names("${CMAKE_CURRENT_SOURCE_DIR}" "CMakeLists.txt" PCL_ONEAPI_MODULES_NAMES PCL_ONEAPI_MODULES_DIRS)
    set(PCL_ONEAPI_MODULES_NAMES_UNSORTED ${PCL_ONEAPI_MODULES_NAMES})
    topological_sort(PCL_ONEAPI_MODULES_NAMES PCL_ _DEPENDS)
    sort_relative(PCL_ONEAPI_MODULES_NAMES_UNSORTED PCL_ONEAPI_MODULES_NAMES PCL_ONEAPI_MODULES_DIRS)
    foreach(subdir ${PCL_ONEAPI_MODULES_DIRS})
      add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/${subdir}")
    endforeach()
# If PROJECT_NAME is not defined, that means user runs cmake on this directly.
else()
    ### ---[ PCL global CMake
    cmake_minimum_required(VERSION 3.10 FATAL_ERROR)

    if(POLICY CMP0074)
      # 1. Remove with 3.12.4.
      # 2. Remove search paths with *_ROOT since they will be automatically checked
      cmake_policy(SET CMP0074 NEW)
    endif()

    set(CMAKE_CXX_FLAGS " -Wall -Wpedantic -Wno-unknown-warning-option -Wno-option-ignored -Wno-unknown-pragmas -Wno-pass-failed -Wno-unneeded-internal-declaration -Wno-unused-function -Wno-gnu-anonymous-struct -Wno-nested-anon-types -Wno-extra-semi -Wno-unused-local-typedef -Wno-unused-command-line-argument -fsycl -fsycl-unnamed-lambda -ferror-limit=1 -fsycl-device-code-split=${PCL_ONEAPI_DEVICE_CODE_SPLIT}")
    set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "possible configurations" FORCE)

    # In case the user does not setup CMAKE_BUILD_TYPE, assume it's RelWithDebInfo
    if("${CMAKE_BUILD_TYPE}" STREQUAL "")
      set(CMAKE_BUILD_TYPE Release CACHE STRING "build type default to Release" FORCE)
    endif()

    project(PCL-ONEAPI VERSION 1.15.1)
    set(PCL_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
    set(PCL_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
    set(PCL_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
    string(TOLOWER ${PROJECT_NAME} PROJECT_NAME_LOWER)

    validate_oneapi_sycl_compiler()

    ### ---[ Find universal dependencies
    set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Modules/" ${CMAKE_MODULE_PATH})

    # ---[ Include pkgconfig
    include(FindPkgConfig)

    # Update the documentation string of CMAKE_BUILD_TYPE for GUIs
    set(CMAKE_BUILD_TYPE "${CMAKE_BUILD_TYPE}" CACHE STRING
        "Choose the type of build, options are: None Debug Release RelWithDebInfo MinSizeRel."
        FORCE)

    set(CMAKE_CXX_FLAGS_DEFAULT "")

    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_verbosity.cmake")
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_targets.cmake")
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_options.cmake")

    include_directories(${FLANN_INCLUDE})
    if(${PCL_ENABLE_CCACHE})
      include (UseCompilerCache)
      UseCompilerCache(ccache REQUIRED)
    endif()

    # Enable verbose timing display?
    if(CMAKE_TIMING_VERBOSE AND UNIX)
      set_property(GLOBAL PROPERTY RULE_MESSAGES OFF)
      set_property(GLOBAL PROPERTY RULE_LAUNCH_COMPILE "${CMAKE_SOURCE_DIR}/cmake/custom_output.sh")
    endif()

    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_utils.cmake")
    DISSECT_VERSION()
    GET_OS_INFO()
    SET_INSTALL_DIRS()

    set(PCL_OUTPUT_LIB_DIR "${PCL-ONEAPI_BINARY_DIR}/${LIB_INSTALL_DIR}")
    set(PCL_OUTPUT_BIN_DIR "${PCL-ONEAPI_BINARY_DIR}/${BIN_INSTALL_DIR}")
    make_directory("${PCL_OUTPUT_LIB_DIR}")
    make_directory("${PCL_OUTPUT_BIN_DIR}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
    # set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
    # set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
    if(WIN32)
      set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
      set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
      foreach(config ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER ${config} CONFIG)
        set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${CONFIG} "${PCL_OUTPUT_LIB_DIR}")
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CONFIG} "${PCL_OUTPUT_LIB_DIR}")
        # ---[ Windows requires DLLs (shared libraries) to be installed in the same directory as executables
        set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${CONFIG} "${PCL_OUTPUT_LIB_DIR}")
      endforeach()
    else()
      set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PCL_OUTPUT_LIB_DIR}")
      set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PCL_OUTPUT_BIN_DIR}")
    endif()

    # Add an "uninstall" target
    set(UNINSTALL_TARGET_NAME uninstall)
    configure_file("${PCL-ONEAPI_SOURCE_DIR}/cmake/uninstall_target.cmake.in"
                   "${PCL-ONEAPI_BINARY_DIR}/uninstall_target.cmake" IMMEDIATE @ONLY)
    add_custom_target(${UNINSTALL_TARGET_NAME} "${CMAKE_COMMAND}" -P
                      "${PCL-ONEAPI_BINARY_DIR}/uninstall_target.cmake")

    ###
    # this is copy paste form http://www.itk.org/Wiki/CMake_RPATH_handling
    # in order to always make a full statement RPATH
    ###
    set(CMAKE_SKIP_BUILD_RPATH  FALSE)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
    set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/${LIB_INSTALL_DIR}")
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
    LIST(FIND CMAKE_PLATFORM_IMPLICIT_LINK_DIRECTORIES "${CMAKE_INSTALL_PREFIX}/${LIB_INSTALL_DIR}" is_system_dir)
    if("${is_system_dir}" STREQUAL "-1")
        set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/${LIB_INSTALL_DIR}")
    endif()

    # OpenMP (optional)
    option(WITH_OPENMP "Build with parallelization using OpenMP" TRUE)
    if(WITH_OPENMP)
      find_package(OpenMP COMPONENTS C CXX)
    endif()
    if(OpenMP_FOUND)
      string(APPEND CMAKE_C_FLAGS " ${OpenMP_C_FLAGS}")
      string(APPEND CMAKE_CXX_FLAGS " ${OpenMP_CXX_FLAGS}")
      if(${CMAKE_VERSION} VERSION_LESS "3.7")
        message(STATUS "Found OpenMP")
      else()
        # We could use OpenMP_CXX_VERSION starting from CMake 3.9, but this value is only available on first run of CMake (see https://gitlab.kitware.com/cmake/cmake/issues/19150),
        # so we use always OpenMP_CXX_SPEC_DATE, which is available since CMake 3.7.
        message(STATUS "Found OpenMP, spec date ${OpenMP_CXX_SPEC_DATE}")
      endif()
    else()
      message(STATUS "Not found OpenMP")
    endif()

    # Threads (required)
    find_package(Threads REQUIRED)
    set(PCL_ONEAPI_PCL_PREFIX "$ENV{PCL_PREFIX}" CACHE PATH
        "Prefix of the upstream PCL installation used by the oneAPI extension")
    if(PCL_ONEAPI_PCL_PREFIX AND NOT IS_DIRECTORY "${PCL_ONEAPI_PCL_PREFIX}")
      message(FATAL_ERROR
        "PCL_ONEAPI_PCL_PREFIX must name an installed upstream PCL prefix.")
    endif()
    if(PCL_ONEAPI_PCL_PREFIX)
      find_package(PCL 1.15.1 CONFIG REQUIRED COMPONENTS common kdtree search
        PATHS "${PCL_ONEAPI_PCL_PREFIX}" NO_DEFAULT_PATH)
    else()
      find_package(PCL 1.15.1 CONFIG REQUIRED COMPONENTS common kdtree search)
    endif()
    if(TARGET FLANN::FLANN)
      set(FLANN_FOUND TRUE)
    endif()
    find_flann_oneapi_package()
    
    include_directories(${PCL_INCLUDE_DIRS})
    link_directories(${PCL_LIBRARY_DIRS})
    set(PCL_ONEAPI_MODULES_DIRS
      common
      utils
      kdtree
      search
      octree
      features
      filters
      registration
      sample_consensus
      segmentation
      surface
      surface_omp)
    foreach(subdir ${PCL_ONEAPI_MODULES_DIRS})
      add_subdirectory("${PCL-ONEAPI_SOURCE_DIR}/${subdir}")
    endforeach()

    # Upstream PCL may provide these targets, preventing their local targets and
    # install rules from being generated. Their public headers remain part of
    # this extension's API and must be available from the standalone prefix.
    if(PCL_ONEAPI_EXTENSION_ONLY)
      install(DIRECTORY "${PCL-ONEAPI_SOURCE_DIR}/kdtree/include/pcl/oneapi/kdtree"
              DESTINATION "${INCLUDE_INSTALL_DIR}/oneapi"
              COMPONENT pcl_oneapi_dev)
      install(DIRECTORY "${PCL-ONEAPI_SOURCE_DIR}/search/include/pcl/oneapi/search"
              DESTINATION "${INCLUDE_INSTALL_DIR}/oneapi"
              COMPONENT pcl_oneapi_dev)
    endif()



    ### ---[ Configure PCLConfig.cmake
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_pclconfig.cmake")

    ### ---[ Package creation
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_all_in_one_installer.cmake")
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/pcl_cpack.cmake")

    if(CPACK_GENERATOR)
      message(STATUS "Found CPack generators: ${CPACK_GENERATOR}")
      PCL_MAKE_CPACK_INPUT()
      set(CPACK_PROJECT_CONFIG_FILE "${PCL_CPACK_CFG_FILE}")
      include(CPack)
    endif()
    ### ---[ Make a pretty picture of the dependency graph
    include("${PCL-ONEAPI_SOURCE_DIR}/cmake/dep_graph.cmake")
    MAKE_DEP_GRAPH()

    ### ---[ Finish up
    PCL_WRITE_STATUS_REPORT()
    PCL_RESET_MAPS()
endif()
