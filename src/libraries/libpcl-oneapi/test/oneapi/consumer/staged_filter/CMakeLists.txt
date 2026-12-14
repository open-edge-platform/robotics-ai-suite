cmake_minimum_required(VERSION 3.22 FATAL_ERROR)

# C is needed by VTK's find_package(MPI COMPONENTS C), pulled in via PCLConfig.
project(PCLOneAPIStagedFilterConsumer LANGUAGES C CXX)

include(CTest)

find_package(PCL CONFIG REQUIRED COMPONENTS
  common
  filters
  kdtree
  octree
  registration
  sample_consensus
  search
  segmentation
  surface)
find_package(PCL-ONEAPI CONFIG REQUIRED COMPONENTS
  oneapi_common
  oneapi_features
  oneapi_filters
  oneapi_kdtree
  oneapi_octree
  oneapi_registration
  oneapi_sample_consensus
  oneapi_search
  oneapi_segmentation
  oneapi_surface
  oneapi_surface_omp)

get_filename_component(oneapi_package_prefix "${PCL-ONEAPI_DIR}/../.." ABSOLUTE)
get_filename_component(pcl_package_prefix "${PCL_DIR}/../.." ABSOLUTE)
foreach(oneapi_component
  ONEAPI_COMMON
  ONEAPI_FEATURES
  ONEAPI_FILTERS
  ONEAPI_KDTREE
  ONEAPI_OCTREE
  ONEAPI_REGISTRATION
  ONEAPI_SAMPLE_CONSENSUS
  ONEAPI_SEARCH
  ONEAPI_SEGMENTATION
  ONEAPI_SURFACE
  ONEAPI_SURFACE_OMP)
  string(FIND "${PCL_${oneapi_component}_LIBRARY}" "${oneapi_package_prefix}/" target_in_package)
  if(NOT target_in_package EQUAL 0)
    message(FATAL_ERROR
      "pcl_${oneapi_component} resolves outside the PCL-ONEAPI package: "
      "${PCL_${oneapi_component}_LIBRARY}")
  endif()
endforeach()

add_executable(oneapi_staged_filter_consumer main.cpp)
target_compile_features(oneapi_staged_filter_consumer PRIVATE cxx_std_17)
target_link_libraries(oneapi_staged_filter_consumer PRIVATE
  pcl_oneapi_common
  pcl_oneapi_filters)

add_test(NAME oneapi_staged_filter_consumer COMMAND oneapi_staged_filter_consumer)
set_tests_properties(oneapi_staged_filter_consumer PROPERTIES
  ENVIRONMENT "LD_LIBRARY_PATH=${oneapi_package_prefix}/lib64:${oneapi_package_prefix}/lib:${pcl_package_prefix}/lib64:${pcl_package_prefix}/lib:$ENV{LD_LIBRARY_PATH}")

add_executable(oneapi_staged_registration_consumer registration.cpp)
target_compile_features(oneapi_staged_registration_consumer PRIVATE cxx_std_17)
target_link_libraries(oneapi_staged_registration_consumer PRIVATE
  pcl_oneapi_registration)
add_test(NAME oneapi_staged_registration_consumer COMMAND oneapi_staged_registration_consumer)
set_tests_properties(oneapi_staged_registration_consumer PROPERTIES
  ENVIRONMENT "LD_LIBRARY_PATH=${oneapi_package_prefix}/lib64:${oneapi_package_prefix}/lib:${pcl_package_prefix}/lib64:${pcl_package_prefix}/lib:$ENV{LD_LIBRARY_PATH}")

add_executable(oneapi_staged_components_consumer components.cpp)
target_compile_features(oneapi_staged_components_consumer PRIVATE cxx_std_17)
target_compile_options(oneapi_staged_components_consumer PRIVATE
  -fiopenmp)
target_link_options(oneapi_staged_components_consumer PRIVATE -fiopenmp)
target_link_libraries(oneapi_staged_components_consumer PRIVATE
  ${PCL-ONEAPI_LIBRARIES})

foreach(component search features octree consensus surface surface_omp)
  add_test(NAME oneapi_staged_${component}_consumer
           COMMAND oneapi_staged_components_consumer ${component})
  set_tests_properties(oneapi_staged_${component}_consumer PROPERTIES
    ENVIRONMENT "LD_LIBRARY_PATH=${oneapi_package_prefix}/lib64:${oneapi_package_prefix}/lib:${pcl_package_prefix}/lib64:${pcl_package_prefix}/lib:$ENV{LD_LIBRARY_PATH}")
endforeach()