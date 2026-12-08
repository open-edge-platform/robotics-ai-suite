set(SUBSYS_NAME oneapi_surface)
set(SUBSYS_PATH oneapi/surface)
set(SUBSYS_DESC "Point cloud oneAPI surface library")
set(SUBSYS_DEPS common oneapi_common oneapi_kdtree kdtree surface)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  "include/pcl/oneapi/surface/convex_hull.h"
  "include/pcl/oneapi/surface/mls.h"
  "include/pcl/oneapi/surface/processing.h"
)

set(impl_incs
  "include/pcl/oneapi/surface/impl/processing.hpp"
  "include/pcl/oneapi/surface/impl/mls.hpp"
)

set(srcs
  src/convex_hull.cpp
  src/dpcpp/convex_hull.dp.cpp
  src/mls.cpp
)

if(WIN32)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Qiopenmp")
else()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fiopenmp")
endif()

set(LIB_NAME "pcl_${SUBSYS_NAME}")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/dpcpp" "${CMAKE_CURRENT_SOURCE_DIR}/../containers/include" "${CMAKE_CURRENT_SOURCE_DIR}/../utils/include"  "${CMAKE_CURRENT_SOURCE_DIR}/../common/include")
PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs})
target_link_libraries("${LIB_NAME}" pcl_oneapi_common pcl_oneapi_kdtree pcl_kdtree pcl_oneapi_search pcl_search pcl_surface FLANN::FLANN flann_oneapi::flann_oneapi)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
