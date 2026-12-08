set(SUBSYS_NAME oneapi_octree)
set(SUBSYS_PATH oneapi/octree)
set(SUBSYS_DESC "Point cloud oneAPI octree library")
set(SUBSYS_DEPS common oneapi_common)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/utils")

set(srcs
  src/dpcpp/radius_search.cpp
  src/dpcpp/octree_host.cpp
  src/dpcpp/octree_builder.cpp
  src/dpcpp/octree_iterator.hpp
  src/dpcpp/approx_nsearch.cpp
  src/dpcpp/knn_search.cpp
  src/octree.cpp
)

set(incs
  include/pcl/oneapi/octree/octree.hpp
  include/pcl/oneapi/octree/device_format.hpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")

PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs})
target_link_libraries("${LIB_NAME}" pcl_common pcl_oneapi_common)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"  "${CMAKE_CURRENT_SOURCE_DIR}/../utils/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
