set(SUBSYS_NAME tests_oneapi_search)
set(SUBSYS_DESC "Point cloud library OneAPI search module unit tests")
PCL_SET_TEST_DEPENDENCIES(SUBSYS_DEPS oneapi_search oneapi_kdtree oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

add_definitions("-DFLANN_USE_DPCPP")
PCL_ADD_TEST(oneapi_kdtree_search test_oneapi_kdtree_search
             FILES test_oneapi_kdtree.cpp
             LINK_WITH pcl_gtest pcl_io pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common)

if(WIN32)
set_target_properties(test_oneapi_kdtree_search
                        PROPERTIES VS_DEBUGGER_ENVIRONMENT  "SYCL_DEVICE_FILTER=ext_oneapi_level_zero:gpu
PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin")

endif()
