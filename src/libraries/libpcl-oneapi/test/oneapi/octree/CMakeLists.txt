set(SUBSYS_NAME tests_oneapi_octree)
set(SUBSYS_DESC "Point cloud library oneAPI octree tests")
set(SUBSYS_DEPS common octree oneapi_octree io)
set(DEFAULT ON)
set(build TRUE)
set(REASON "")
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()


PCL_ADD_TEST(oneapi_octree_radius_search_function test_oneapi_octree_radius_search_function FILES test_oneapi_radius_search_function.cpp LINK_WITH pcl_gtest pcl_common pcl_octree pcl_oneapi_octree pcl_io yaml-cpp
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/octree_config.yaml")

PCL_ADD_TEST(oneapi_octree_approx_nearest_function test_oneapi_octree_approx_nearest_function 
                    FILES test_oneapi_approx_nearest_function.cpp 
                    LINK_WITH pcl_gtest pcl_common pcl_octree pcl_oneapi_common pcl_oneapi_octree pcl_io
                    ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_P.pcd" "${CMAKE_CURRENT_SOURCE_DIR}/../data/test_Q.pcd")

PCL_ADD_TEST(oneapi_octree_knn_search_function test_oneapi_octree_knn_search_function FILES test_oneapi_knn_search_function.cpp LINK_WITH pcl_gtest pcl_common pcl_octree pcl_oneapi_octree)

