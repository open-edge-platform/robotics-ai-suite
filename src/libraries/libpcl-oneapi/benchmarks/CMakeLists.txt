set(SUBSYS_NAME benchmarks)
set(SUBSYS_DESC "Point cloud library benchmarks")
set(SUBSYS_DEPS common filters features search kdtree io)

PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" OFF)
PCL_SUBSYS_DEPEND(build NAME ${SUBSYS_NAME} DEPS ${SUBSYS_DEPS})
if(NOT build)
  return()
endif()

find_package(benchmark REQUIRED)
get_target_property(BenchmarkBuildType benchmark::benchmark TYPE)

add_custom_target(run_benchmarks)

PCL_ADD_BENCHMARK(features_normal_3d FILES features/normal_3d.cpp
                  LINK_WITH pcl_io pcl_search pcl_features
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/table_scene_mug_stereo_textured.pcd"
                            "${PCL_SOURCE_DIR}/test/milk_cartoon_all_small_clorox.pcd")

PCL_ADD_BENCHMARK(filters_voxel_grid FILES filters/voxel_grid.cpp
                  LINK_WITH pcl_io pcl_filters
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/table_scene_mug_stereo_textured.pcd"
                            "${PCL_SOURCE_DIR}/test/milk_cartoon_all_small_clorox.pcd")

PCL_ADD_BENCHMARK(filters_radius_outlier_removal FILES filters/radius_outlier_removal.cpp
                  LINK_WITH pcl_io pcl_filters
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/table_scene_mug_stereo_textured.pcd"
                            "${PCL_SOURCE_DIR}/test/milk_cartoon_all_small_clorox.pcd")

PCL_ADD_BENCHMARK(search_radius_search FILES search/radius_search.cpp
                  LINK_WITH pcl_io pcl_search pcl_filters
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/table_scene_mug_stereo_textured.pcd")

PCL_ADD_BENCHMARK(oneapi_kdtree FILES oneapi/kdtree.cpp
                  LINK_WITH pcl_io pcl_kdtree pcl_oneapi_kdtree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test_0.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/test_1.pcd")
target_compile_options(benchmark_oneapi_kdtree PRIVATE -fsycl)
target_link_options(benchmark_oneapi_kdtree PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_filters FILES oneapi/filters.cpp
                  LINK_WITH pcl_io pcl_filters pcl_oneapi_filters pcl_oneapi_kdtree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/using_kinfu_large_scale_output.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/table_scene_lms400.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/cloud.pcd")
target_compile_options(benchmark_oneapi_filters PRIVATE -fsycl)
target_link_options(benchmark_oneapi_filters PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_octree FILES oneapi/octree.cpp
                  LINK_WITH pcl_io pcl_octree pcl_oneapi_octree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test_0.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/test_1.pcd")
target_compile_options(benchmark_oneapi_octree PRIVATE -fsycl)
target_link_options(benchmark_oneapi_octree PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_features FILES oneapi/features.cpp
                  LINK_WITH pcl_io pcl_features pcl_search pcl_oneapi_features pcl_oneapi_kdtree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/cturtle.pcd")
target_compile_options(benchmark_oneapi_features PRIVATE -fsycl)
target_link_options(benchmark_oneapi_features PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_registration FILES oneapi/registration.cpp
                  LINK_WITH pcl_io pcl_registration pcl_search pcl_oneapi_registration pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test_P.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/test_Q.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/scia_source.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/scia_target.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/scia_source_fpfh33.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/scia_target_fpfh33.pcd")
target_compile_options(benchmark_oneapi_registration PRIVATE -fsycl)
target_link_options(benchmark_oneapi_registration PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_sample_consensus FILES oneapi/sample_consensus.cpp
                  LINK_WITH pcl_io pcl_sample_consensus pcl_oneapi_sample_consensus pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test59.pcd")
target_compile_options(benchmark_oneapi_sample_consensus PRIVATE -fsycl)
target_link_options(benchmark_oneapi_sample_consensus PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_search FILES oneapi/search.cpp
                  LINK_WITH pcl_io pcl_search pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test_0.pcd"
                            "${PCL_SOURCE_DIR}/test/oneapi/data/test_1.pcd")
target_compile_options(benchmark_oneapi_search PRIVATE -fsycl)
target_link_options(benchmark_oneapi_search PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_segmentation FILES oneapi/segmentation.cpp
                  LINK_WITH pcl_io pcl_sample_consensus pcl_segmentation pcl_oneapi_segmentation pcl_oneapi_sample_consensus pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/test59.pcd")
target_compile_options(benchmark_oneapi_segmentation PRIVATE -fsycl)
target_link_options(benchmark_oneapi_segmentation PRIVATE -fsycl)

PCL_ADD_BENCHMARK(oneapi_surface FILES oneapi/surface.cpp
                  LINK_WITH pcl_io pcl_surface pcl_oneapi_surface pcl_oneapi_kdtree pcl_search pcl_oneapi_common
                  ARGUMENTS "${PCL_SOURCE_DIR}/test/oneapi/data/milk_color.pcd")
target_compile_options(benchmark_oneapi_surface PRIVATE -fsycl)
target_link_options(benchmark_oneapi_surface PRIVATE -fsycl)

if(QHULL_FOUND)
  PCL_ADD_BENCHMARK(oneapi_surface_convex_hull FILES oneapi/surface_convex_hull.cpp
                    LINK_WITH pcl_io pcl_surface pcl_oneapi_surface pcl_oneapi_common
                    ARGUMENTS "${PCL_SOURCE_DIR}/test/bun0.pcd")
  target_compile_options(benchmark_oneapi_surface_convex_hull PRIVATE -fsycl)
  target_link_options(benchmark_oneapi_surface_convex_hull PRIVATE -fsycl)
endif()
          