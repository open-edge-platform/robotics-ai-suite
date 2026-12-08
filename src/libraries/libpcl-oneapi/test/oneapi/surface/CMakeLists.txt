set(SUBSYS_NAME tests_oneapi_surface)
set(SUBSYS_DESC "Point cloud library oneAPI surface tests")
set(SUBSYS_DEPS common oneapi_common oneapi_surface io surface search kdtree oneapi_kdtree)
set(DEFAULT ON)
set(build TRUE)
set(REASON "")
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_mls_functional test_oneapi_mls
             FILES test_mls.cpp
             LINK_WITH pcl_gtest pcl_io pcl_oneapi_surface pcl_surface pcl_oneapi_kdtree pcl_search pcl_oneapi_common yaml-cpp
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/mls_config.yaml")
set_tests_properties(oneapi_mls_functional PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

if(QHULL_FOUND)
  PCL_ADD_TEST(oneapi_pseudo_convex_hull_functional test_oneapi_pseudo_convex_hull_function
               FILES test_oneapi_pseudo_convex_hull_function.cpp
               LINK_WITH pcl_gtest pcl_io pcl_oneapi_surface pcl_surface pcl_oneapi_kdtree pcl_search pcl_oneapi_common
               ARGUMENTS "${CMAKE_SOURCE_DIR}/test/bun0.pcd")
endif()


if(WIN32)
  set(oneapi_surface_test_targets test_oneapi_mls)
  if(QHULL_FOUND)
    list(APPEND oneapi_surface_test_targets
      test_oneapi_pseudo_convex_hull_function)
  endif()
  set_target_properties(${oneapi_surface_test_targets}
                        PROPERTIES VS_DEBUGGER_ENVIRONMENT  "SYCL_DEVICE_FILTER=ext_oneapi_level_zero:gpu
PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin;${YAML_CPP_BIN}")
endif()
