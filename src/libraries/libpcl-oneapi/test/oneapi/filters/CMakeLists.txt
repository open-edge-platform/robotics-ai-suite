set(SUBSYS_NAME tests_oneapi_filters)
set(SUBSYS_DESC "Point cloud library oneAPI filters module unit tests")
set(SUBSYS_DEPS common filters search kdtree oneapi_common oneapi_filters)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_passthrough test_oneapi_passthrough
             FILES test_oneapi_passthrough.cpp
             LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters pcl_io
             ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/table_scene_lms400.pcd")

PCL_ADD_TEST(oneapi_passthrough_edge_cases test_oneapi_passthrough_edge_cases
             FILES test_oneapi_passthrough_edge_cases.cpp
             LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters)

PCL_ADD_TEST(oneapi_voxel_grid test_oneapi_voxel_grid
            FILES test_oneapi_voxel_grid.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters pcl_io
            ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/table_scene_lms400.pcd")

PCL_ADD_TEST(oneapi_voxel_grid_edge_cases test_oneapi_voxel_grid_edge_cases
            FILES test_oneapi_voxel_grid_edge_cases.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters)

PCL_ADD_TEST(oneapi_extract_indices_edge_cases test_oneapi_extract_indices_edge_cases
            FILES test_oneapi_extract_indices_edge_cases.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters)

PCL_ADD_TEST(oneapi_filter_pipeline test_oneapi_filter_pipeline
            FILES test_oneapi_filter_pipeline.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters)

PCL_ADD_TEST(oneapi_statistical_outlier_removal test_oneapi_statistical_outlier_removal
            FILES test_oneapi_statistical_outlier_removal.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters pcl_kdtree pcl_search pcl_io
            ARGUMENTS "${CMAKE_CURRENT_SOURCE_DIR}/../data/table_scene_lms400.pcd")

PCL_ADD_TEST(oneapi_statistical_outlier_removal_edge_cases test_oneapi_statistical_outlier_removal_edge_cases
            FILES test_oneapi_statistical_outlier_removal_edge_cases.cpp
            LINK_WITH pcl_gtest pcl_oneapi_filters pcl_oneapi_common pcl_filters pcl_kdtree pcl_search)
