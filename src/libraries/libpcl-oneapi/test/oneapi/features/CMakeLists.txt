set(SUBSYS_NAME tests_oneapi_features)
set(SUBSYS_DESC "Point cloud library oneAPI features tests")
set(SUBSYS_DEPS common features oneapi_kdtree search kdtree io)
set(DEFAULT ON)
set(build TRUE)
set(REASON "")
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

#string(APPEND CMAKE_CXX_FLAGS " -no-fma -fp-model=precise")

PCL_ADD_TEST(oneAPI_features_normals_function test_oneapi_features_normals_function
             FILES test_normals.cpp
             LINK_WITH pcl_gtest pcl_common pcl_features pcl_oneapi_features pcl_search pcl_kdtree pcl_oneapi_kdtree pcl_oneapi_search pcl_io
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/office_chair_model.pcd")
PCL_ADD_TEST(oneAPI_features_normals_edge_cases test_oneapi_features_normals_edge_cases
             FILES test_normals_edge_cases.cpp
             LINK_WITH pcl_gtest pcl_common pcl_features pcl_oneapi_features pcl_search pcl_kdtree pcl_oneapi_kdtree pcl_oneapi_search)
