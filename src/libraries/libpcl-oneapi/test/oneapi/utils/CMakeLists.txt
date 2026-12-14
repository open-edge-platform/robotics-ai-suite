set(SUBSYS_NAME tests_oneapi_utils)
set(SUBSYS_DESC "Point cloud library oneAPI utility unit tests")
set(SUBSYS_DEPS common oneapi_utils)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

#PCL_ADD_TEST(oneapi_segmented_sort test_oneapi_segmented_sort
#             FILES test_oneapi_segmented_sort.cpp
#             LINK_WITH pcl_gtest pcl_oneapi_utils pcl_oneapi_containers)

#PCL_ADD_TEST(oneapi_segmented_sort_perf test_oneapi_segmented_sort_perf
#             FILES test_oneapi_segmented_sort_perf.cpp
#             LINK_WITH pcl_gtest pcl_oneapi_utils pcl_oneapi_containers)

#if(WIN32)
#set_target_properties(  test_oneapi_segmented_sort
#                        test_oneapi_segmented_sort_perf
#                        PROPERTIES VS_DEBUGGER_ENVIRONMENT  "SYCL_DEVICE_FILTER=ext_oneapi_level_zero:gpu
#PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin")
#endif()
