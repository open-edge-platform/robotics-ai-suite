set(SUBSYS_NAME tests_oneapi_surface_omp)
set(SUBSYS_DESC "Point cloud library oneapi_surface_omp module unit tests")
PCL_SET_TEST_DEPENDENCIES(SUBSYS_DEPS oneapi_surface_omp)
set(OPT_DEPS io features sample_consensus filters) # module does not depend on these
set(CMAKE_C_COMPILER "icx")
set(CMAKE_CXX_COMPILER "icpx")
set(CMAKE_CXX_STANDARD 17)
set(PCL_CXX_COMPILE_FEATURES cxx_std_17)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fiopenmp -fopenmp-targets=spir64")

PCL_ADD_TEST(gp3_test test_oneapi_greedy_projection_triangulation
             FILES test_greedy_projection_triangulation.cpp
             LINK_WITH pcl_gtest pcl_io pcl_kdtree pcl_surface pcl_oneapi_surface_omp pcl_features pcl_search
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/using_kinfu_large_scale_output.pcd")

if(WIN32)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Qiopenmp -Qopenmp-targets=spir64")
set_target_properties(test_oneapi_greedy_projection_triangulation PROPERTIES VS_PLATFORM_TOOLSET ${INTEL_CPP_COMPILER})
set_target_properties(test_oneapi_greedy_projection_triangulation PROPERTIES VS_DEBUGGER_ENVIRONMENT  "PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin")
set_target_properties(test_oneapi_greedy_projection_triangulation PROPERTIES VS_DEBUGGER_COMMAND_ARGUMENTS "${PCL-ONEAPI-TEST_SOURCE_DIR}/using_kinfu_large_scale_output.pcd")
endif()
