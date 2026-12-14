set(SUBSYS_NAME oneapi_kdtree)
set(SUBSYS_PATH oneapi/kdtree)
set(SUBSYS_DESC "Point cloud oneAPI kdtree library")
set(SUBSYS_DEPS oneapi_common oneapi_utils common kdtree)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} EXT_DEPS flann flann_oneapi)
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  "include/pcl/oneapi/kdtree/kdtree_flann.h"
  "include/pcl/oneapi/kdtree/fixed_radius_index.h"
  "include/pcl/oneapi/kdtree/memory_allocation.h"
)

set(impl_incs
  "include/pcl/oneapi/kdtree/impl/fixed_radius_index.hpp"
  "include/pcl/oneapi/kdtree/impl/fixed_radius_search.hpp"
  "include/pcl/oneapi/kdtree/impl/kdtree_flann.hpp"
)

set(srcs
  src/kdtree_flann.cpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")
find_package(TBB REQUIRED)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs} )
target_link_libraries("${LIB_NAME}" pcl_common pcl_oneapi_common pcl_oneapi_utils pcl_kdtree FLANN::FLANN flann_oneapi::flann_oneapi TBB::tbb)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS} EXT_DEPS flann flann-oneapi)

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
