set SYCL_ENABLE_DEFAULT_CONTEXTS=1
set SYCL_CACHE_PERSISTENT=1
set ONEAPI_DEVICE_SELECTOR=level_zero:gpu
#set ONEAPI_DEVICE_SELECTOR=opencl:cpu
set PATH=%PATH%;C:\Program Files (x86)\flann\bin\
set PATH=%PATH%;C:\Program Files (x86)\PCL\bin;C:\Program Files (x86)\PCL-ONEAPI\bin;C:\Program Files\PCL 1.12.1\3rdParty\VTK\bin;C:\Program Files\OpenNI2\Redist;C:\Program Files\PCL 1.12.1\3rdParty\Qhull\bin;C:\Program Files (x86)\YAML_CPP\bin;

cd build
.\registration\Release\test_oneapi_correspondence_estimation.exe
.\registration\Release\test_oneapi_registration.exe
.\registration\Release\test_oneapi_scia.exe
@REM # Search
.\search\Release\test_oneapi_kdtree_search.exe
@REM #KdTree
.\kdtree\Release\test_oneapi_kdtree.exe
@REM # Octree
.\octree\Release\test_oneapi_octree_radius_search_function.exe
.\octree\Release\test_oneapi_octree_knn_search_function.exe
.\octree\Release\test_oneapi_octree_approx_nearest_function.exe
@REM # Sample Consensus
.\sample_consensus\Release\test_oneapi_sample_consensus_plane_models.exe
@REM # Segmentation
.\segmentation\Release\test_oneapi_segmentation.exe
@REM # Convex Hull
@REM .\surface\Release\test_oneapi_convex_hull_function.exe ../../bun0.pcd
@REM # MLS
.\surface\Release\test_oneapi_mls.exe
@REM # VoxelGrid
.\filters\Release\test_oneapi_voxel_grid.exe
@REM # Passthrough
.\filters\Release\test_oneapi_passthrough.exe
@REM # Statistical Outlier Removal
.\filters\Release\test_oneapi_statistical_outlier_removal.exe
@REM # Normal Estimation
.\features\Release\test_oneapi_features_normals_function.exe
