#!/bin/bash
# Note: Modern benchmarking has migrated to Google Benchmark targets under
# benchmarks/oneapi/ (e.g., benchmark_oneapi_filters, benchmark_oneapi_kdtree).
# See DEV_GUIDE.md for details.
export SYCL_CACHE_PERSISTENT=1
#All the tests need to run from build folder
cd "$(dirname $0)/../../build"
# Registration
./test/oneapi/registration/test_oneapi_registration_perf
./test/oneapi/registration/test_oneapi_scia_perf
# Search
./test/oneapi/search/test_oneapi_kdtree_search_perf
#KdTree
./test/oneapi/kdtree/test_oneapi_kdtree_perf
# Octree
./test/oneapi/octree/test_oneapi_octree_radius_search_performance --gtest_filter=*Search_Performance
./test/oneapi/octree/test_oneapi_octree_knn_search_performance
./test/oneapi/octree/test_oneapi_octree_approx_nearest_performance
# Sample Consensus
./test/oneapi/sample_consensus/test_oneapi_sample_consensus_plane_models_perf
# Segmentation
./test/oneapi/segmentation/test_oneapi_segmentation_perf
# MLS
./test/oneapi/surface/test_oneapi_mls_performance
# VoxelGrid
./test/oneapi/filters/test_oneapi_voxel_grid_perf
# Passthrough
./test/oneapi/filters/test_oneapi_passthrough_perf
# Statistical Outlier Removal
./test/oneapi/filters/test_oneapi_statistical_outlier_removal_perf
# Normal Estimation
./test/oneapi/features/test_oneapi_features_normals_performance
# OpenMP Greedy Projection Triangulation
./test/oneapi/surface_omp/test_oneapi_greedy_projection_triangulation
