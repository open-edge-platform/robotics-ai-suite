set SYCL_ENABLE_DEFAULT_CONTEXTS=1
set SYCL_CACHE_PERSISTENT=1
set ONEAPI_DEVICE_SELECTOR=level_zero:gpu
#set ONEAPI_DEVICE_SELECTOR=opencl:cpu
set PATH=%PATH%;C:\Program Files (x86)\flann\bin\
set PATH=%PATH%;C:\Program Files (x86)\PCL\bin;C:\Program Files (x86)\PCL-ONEAPI\bin;C:\Program Files\PCL 1.12.1\3rdParty\VTK\bin;C:\Program Files\OpenNI2\Redist;C:\Program Files\PCL 1.12.1\3rdParty\Qhull\bin;C:\Program Files (x86)\YAML_CPP\bin;

cd build
.\registration\Release\test_oneapi_registration_perf.exe
.\registration\Release\test_oneapi_scia_perf.exe
@REM #Search
.\search\Release\test_oneapi_kdtree_search_perf.exe
@REM #kdTree
.\kdtree\Release\test_oneapi_kdtree_perf.exe
@REM #Octree
.\octree\Release\test_oneapi_octree_radius_search_performance.exe --gtest_filter=*Search_Performance
.\octree\Release\test_oneapi_octree_knn_search_performance.exe
.\octree\Release\test_oneapi_octree_approx_nearest_performance.exe
@REM #Sample Consensus
.\sample_consensus\Release\test_oneapi_sample_consensus_plane_models_perf.exe
@REM #Segmentation
.\segmentation\Release\test_oneapi_segmentation_perf.exe
@REM #Convex Hull
@REM .\surface\Release\test_oneapi_convex_hull_performance.exe ../using_kinfu_large_scale_output.pcd
@REM #MLS
.\surface\Release\test_mls_performance.exe
@REM #VoxelGrid
.\filters\Release\test_oneapi_voxel_grid_perf.exe
@REM #Passthrough
.\filters\Release\test_oneapi_passthrough_perf.exe
@REM #Statistical Outlier Removal
.\filters\Release\test_oneapi_statistical_outlier_removal_perf.exe
@REM #Normal Estimation
.\features\Release\test_oneapi_features_normals_performance.exe
@REM #OpenMP Greedy Projection Triangulation
.\surface_omp\Release\test_oneapi_greedy_projection_triangulation.exe
