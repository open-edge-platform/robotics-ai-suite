set(SUBSYS_NAME tests_oneapi_sample_consensus)
set(SUBSYS_DESC "Point cloud library oneAPI sample_consensus module unit tests")
set(SUBSYS_DEPS common search sample_consensus oneapi_sample_consensus oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_sample_consensus_plane_models test_oneapi_sample_consensus_plane_models
             FILES test_oneapi_sample_consensus_plane_models.cpp
             LINK_WITH pcl_gtest pcl_io pcl_oneapi_sample_consensus pcl_sample_consensus pcl_oneapi_common
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/sac_plane_test.pcd")

if(WIN32)
set_target_properties(test_oneapi_sample_consensus_plane_models
                        PROPERTIES VS_DEBUGGER_ENVIRONMENT  "SYCL_DEVICE_FILTER=ext_oneapi_level_zero:gpu
PATH=%PATH%;${SYCL_PATH};${PCL_ONEAPI_ROOT}/bin;${FLANN_ROOT}/bin;${PCL_BIN};${VTK_ROOT}/bin;${OPENNI2_BIN};${Qhull_ROOT}/bin")

endif()
