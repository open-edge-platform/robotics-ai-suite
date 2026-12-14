set(SUBSYS_NAME oneapi_sample_consensus)
set(SUBSYS_PATH oneapi/sample_consensus)
set(SUBSYS_DESC "Point cloud oneAPI sample consensus library")
set(SUBSYS_DEPS common oneapi_common)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  "include/pcl/oneapi/sample_consensus/ransac.h"
  "include/pcl/oneapi/sample_consensus/sac.h"
  "include/pcl/oneapi/sample_consensus/sac_model.h"
  "include/pcl/oneapi/sample_consensus/sac_model_plane.h"
  "include/pcl/oneapi/sample_consensus/model_types.h"
  "include/pcl/oneapi/sample_consensus/method_types.h"
)

set(impl_incs
  "include/pcl/oneapi/sample_consensus/impl/ransac.hpp"
  "include/pcl/oneapi/sample_consensus/impl/sac_model_plane.hpp"
)

set(srcs
  src/sac.cpp
  src/sac_model_plane.cpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")

PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} )
target_link_libraries("${LIB_NAME}" pcl_common pcl_oneapi_common)
target_include_directories(${LIB_NAME} PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/../utils/include" "${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
