cd ../test/oneapi
if not exist build\ (
    mkdir build
)
cd build
cmake ..
cmake --build . --target test_oneapi_correspondence_estimation --config Release
cmake --build . --target test_oneapi_registration --config Release
cmake --build . --target test_oneapi_scia --config Release
cmake --build . --target test_oneapi_kdtree_search --config Release
cmake --build . --target test_oneapi_kdtree --config Release
cmake --build . --target test_oneapi_octree_radius_search_function --config Release
cmake --build . --target test_oneapi_octree_knn_search_function --config Release
cmake --build . --target test_oneapi_octree_approx_nearest_function --config Release
cmake --build . --target test_oneapi_sample_consensus_plane_models --config Release
cmake --build . --target test_oneapi_segmentation  --config Release
@REM cmake --build . --target test_oneapi_convex_hull_function  --config Release
cmake --build . --target test_oneapi_mls  --config Release
cmake --build . --target test_oneapi_voxel_grid  --config Release
cmake --build . --target test_oneapi_passthrough  --config Release
cmake --build . --target test_oneapi_statistical_outlier_removal  --config Release
cmake --build . --target test_oneapi_features_normals_function  --config Release



