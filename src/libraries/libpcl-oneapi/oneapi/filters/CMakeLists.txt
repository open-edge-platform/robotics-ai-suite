set(SUBSYS_NAME oneapi_filters)
set(SUBSYS_PATH oneapi/filters)
set(SUBSYS_DESC "Point cloud oneAPI filter library")
set(SUBSYS_DEPS oneapi_common oneapi_search oneapi_kdtree kdtree common)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  "include/pcl/${SUBSYS_PATH}/filter.h"
  "include/pcl/${SUBSYS_PATH}/filter_indices.h"
  "include/pcl/${SUBSYS_PATH}/extract_indices.h"
  "include/pcl/${SUBSYS_PATH}/passthrough.h"
  "include/pcl/${SUBSYS_PATH}/voxel_grid.h"
  "include/pcl/${SUBSYS_PATH}/statistical_outlier_removal.h"
)

set(impl_incs
  "include/pcl/${SUBSYS_PATH}/impl/filter.hpp"
  "include/pcl/${SUBSYS_PATH}/impl/filter_indices.hpp"
  "include/pcl/${SUBSYS_PATH}/impl/extract_indices.hpp"
  "include/pcl/${SUBSYS_PATH}/impl/passthrough.hpp"
  "include/pcl/${SUBSYS_PATH}/impl/voxel_grid.hpp"
  "include/pcl/${SUBSYS_PATH}/impl/statistical_outlier_removal.hpp"
)

set(srcs
  src/filter.cpp
  src/filter_indices.cpp
  src/extract_indices.cpp
  src/passthrough.cpp
  src/voxel_grid.cpp
  src/statistical_outlier_removal.cpp
)

find_package(TBB REQUIRED)

set(LIB_NAME "pcl_${SUBSYS_NAME}")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")

PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs})
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries("${LIB_NAME}"  pcl_oneapi_search pcl_oneapi_kdtree pcl_oneapi_common pcl_kdtree pcl_common FLANN::FLANN flann_oneapi::flann_oneapi TBB::tbb)
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
