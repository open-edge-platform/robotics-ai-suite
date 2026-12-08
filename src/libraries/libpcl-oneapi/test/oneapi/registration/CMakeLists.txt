set(SUBSYS_NAME tests_oneapi_registration)
set(SUBSYS_DESC "Point cloud library registration module unit tests")
set(SUBSYS_DEPS common kdtree search registration oneapi_registration io oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_registration_test test_oneapi_registration
              FILES test_oneapi_registration.cpp
              LINK_WITH pcl_gtest pcl_io pcl_registration pcl_oneapi_registration pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common
              ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_P.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_Q.pcd")

PCL_ADD_TEST(oneapi_scia_test test_oneapi_scia
              FILES test_oneapi_scia.cpp
              LINK_WITH pcl_gtest pcl_io pcl_registration pcl_oneapi_registration pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common
              ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/scia_source.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/scia_target.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/scia_source_fpfh33.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/scia_target_fpfh33.pcd")

PCL_ADD_TEST(oneapi_correspondence_estimation_test test_oneapi_correspondence_estimation
              FILES test_oneapi_correspondence_estimation.cpp
              LINK_WITH pcl_gtest pcl_io pcl_registration pcl_oneapi_registration pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common
              ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_P.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_Q.pcd")

if(WIN32)
set_target_properties(test_oneapi_correspondence_estimation PROPERTIES VS_DEBUGGER_ENVIRONMENT  "SYCL_DEVICE_FILTER=ext_oneapi_level_zero:gpu
PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin")
endif()
