set(SUBSYS_NAME tests_oneapi_segmentation)
set(SUBSYS_DESC "Point cloud library oneAPI segmentation module unit tests")
set(SUBSYS_DEPS io common search segmentation sample_consensus oneapi_segmentation oneapi_sample_consensus oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_segmentation test_oneapi_segmentation
             FILES test_oneapi_segmentation.cpp
             LINK_WITH pcl_gtest pcl_io pcl_segmentation pcl_oneapi_sample_consensus pcl_oneapi_segmentation pcl_oneapi_common
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/test59.pcd")

