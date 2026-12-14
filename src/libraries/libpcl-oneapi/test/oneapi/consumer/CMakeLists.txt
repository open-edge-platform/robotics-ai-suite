cmake_minimum_required(VERSION 3.22 FATAL_ERROR)

# C is needed by VTK's find_package(MPI COMPONENTS C), pulled in via PCLConfig.
project(PCLOneAPIConsumerTests LANGUAGES C CXX)

include(CTest)

find_package(PCL CONFIG REQUIRED COMPONENTS common filters sample_consensus registration segmentation octree search surface)
find_package(PCL-ONEAPI CONFIG REQUIRED COMPONENTS oneapi_common oneapi_filters oneapi_octree oneapi_sample_consensus oneapi_registration oneapi_segmentation oneapi_surface oneapi_surface_omp)
find_package(GTest REQUIRED)

add_executable(test_oneapi_common_memory
  ../common/test_oneapi_common_memory.cpp)
target_compile_features(test_oneapi_common_memory PRIVATE cxx_std_17)
target_compile_options(test_oneapi_common_memory PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_common_memory PRIVATE -fsycl)
target_include_directories(test_oneapi_common_memory SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_common_memory PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_common_memory COMMAND test_oneapi_common_memory)

add_executable(test_oneapi_octree
  ../octree/test_oneapi_octree_consumer.cpp)
target_compile_features(test_oneapi_octree PRIVATE cxx_std_17)
target_compile_options(test_oneapi_octree PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_octree PRIVATE -fsycl)
target_include_directories(test_oneapi_octree SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_octree PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  pcl_oneapi_octree
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_octree COMMAND test_oneapi_octree)

add_executable(test_oneapi_passthrough
  ../filters/test_oneapi_passthrough_consumer.cpp)
target_compile_features(test_oneapi_passthrough PRIVATE cxx_std_17)
target_compile_options(test_oneapi_passthrough PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_passthrough PRIVATE -fsycl)
target_include_directories(test_oneapi_passthrough SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_passthrough PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_passthrough COMMAND test_oneapi_passthrough)

add_executable(test_oneapi_sample_consensus
  ../sample_consensus/test_oneapi_sample_consensus_consumer.cpp)
target_compile_features(test_oneapi_sample_consensus PRIVATE cxx_std_17)
target_compile_options(test_oneapi_sample_consensus PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_sample_consensus PRIVATE -fsycl)
target_include_directories(test_oneapi_sample_consensus SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_sample_consensus PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_sample_consensus COMMAND test_oneapi_sample_consensus)

add_executable(test_oneapi_correspondence_estimation
  ../registration/test_oneapi_correspondence_estimation_consumer.cpp)
target_compile_features(test_oneapi_correspondence_estimation PRIVATE cxx_std_17)
target_compile_options(test_oneapi_correspondence_estimation PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_correspondence_estimation PRIVATE -fsycl)
target_include_directories(test_oneapi_correspondence_estimation SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_correspondence_estimation PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_correspondence_estimation COMMAND test_oneapi_correspondence_estimation)

add_executable(test_oneapi_sac_segmentation
  ../segmentation/test_oneapi_sac_segmentation_consumer.cpp)
target_compile_features(test_oneapi_sac_segmentation PRIVATE cxx_std_17)
target_compile_options(test_oneapi_sac_segmentation PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_sac_segmentation PRIVATE -fsycl)
target_include_directories(test_oneapi_sac_segmentation SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_sac_segmentation PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_sac_segmentation COMMAND test_oneapi_sac_segmentation)

add_executable(test_oneapi_greedy_projection_triangulation
  ../surface_omp/test_oneapi_greedy_projection_triangulation_consumer.cpp)
target_compile_features(test_oneapi_greedy_projection_triangulation PRIVATE cxx_std_17)
target_compile_options(test_oneapi_greedy_projection_triangulation PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_greedy_projection_triangulation PRIVATE -fsycl)
target_include_directories(test_oneapi_greedy_projection_triangulation SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_greedy_projection_triangulation PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_greedy_projection_triangulation
         COMMAND test_oneapi_greedy_projection_triangulation)

add_executable(test_oneapi_moving_least_squares
  ../surface/test_oneapi_moving_least_squares_consumer.cpp)
target_compile_features(test_oneapi_moving_least_squares PRIVATE cxx_std_17)
target_compile_options(test_oneapi_moving_least_squares PRIVATE
  -fsycl
  -fsycl-unnamed-lambda
  -fsycl-device-code-split=per_kernel)
target_link_options(test_oneapi_moving_least_squares PRIVATE -fsycl)
target_include_directories(test_oneapi_moving_least_squares SYSTEM PRIVATE
  ${PCL_INCLUDE_DIRS}
  ${PCL-ONEAPI_INCLUDE_DIRS})
target_link_libraries(test_oneapi_moving_least_squares PRIVATE
  GTest::gtest
  ${PCL_LIBRARIES}
  ${PCL-ONEAPI_LIBRARIES})

add_test(NAME oneapi_moving_least_squares COMMAND test_oneapi_moving_least_squares)