cd ../test/oneapi
if not exist build\ (
    mkdir build
)
cd build
cmake ..
cmake --build . --target test_oneapi_registration_perf --config Release
cmake --build . --target test_oneapi_scia_perf --config Release
cmake --build . --target test_oneapi_kdtree_search_perf --config Release
cmake --build . --target test_oneapi_kdtree_perf --config Release
cmake --build . --target test_oneapi_octree_radius_search_performance --config Release
cmake --build . --target test_oneapi_octree_knn_search_performance --config Release
cmake --build . --target test_oneapi_octree_approx_nearest_performance --config Release
cmake --build . --target test_oneapi_sample_consensus_plane_models_perf --config Release
cmake --build . --target test_oneapi_segmentation_perf --config Release
@REM cmake --build . --target test_oneapi_convex_hull_performance --config Release
cmake --build . --target test_oneapi_mls_performance  --config Release
cmake --build . --target test_oneapi_voxel_grid_perf --config Release
cmake --build . --target test_oneapi_passthrough_perf --config Release
cmake --build . --target test_oneapi_statistical_outlier_removal_perf --config Release
cmake --build . --target test_oneapi_features_normals_performance --config Release
cmake --build . --target test_oneapi_greedy_projection_triangulation --config Release



