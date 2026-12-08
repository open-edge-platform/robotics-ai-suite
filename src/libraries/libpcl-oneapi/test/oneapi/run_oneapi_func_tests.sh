#!/bin/bash
export SYCL_CACHE_PERSISTENT=1
#All the tests need to run from build folder
cd "$(dirname $0)/../../build"
# Registration
./test/oneapi/registration/test_oneapi_correspondence_estimation
./test/oneapi/registration/test_oneapi_registration
./test/oneapi/registration/test_oneapi_scia
# Search
./test/oneapi/search/test_oneapi_kdtree_search
#KdTree
./test/oneapi/kdtree/test_oneapi_kdtree
# Octree
./test/oneapi/octree/test_oneapi_octree_radius_search_function
./test/oneapi/octree/test_oneapi_octree_knn_search_function
./test/oneapi/octree/test_oneapi_octree_approx_nearest_function
# Sample Consensus
./test/oneapi/sample_consensus/test_oneapi_sample_consensus_plane_models
# Segmentation
./test/oneapi/segmentation/test_oneapi_segmentation
# MLS
./test/oneapi/surface/test_oneapi_mls
# VoxelGrid
./test/oneapi/filters/test_oneapi_voxel_grid
# Passthrough
./test/oneapi/filters/test_oneapi_passthrough
# Statistical Outlier Removal
./test/oneapi/filters/test_oneapi_statistical_outlier_removal
# Normal Estimation
./test/oneapi/features/test_oneapi_features_normals_function
# Statistical Outlier Removal OMP
