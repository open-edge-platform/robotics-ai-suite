set(SUBSYS_NAME oneapi_registration)
set(SUBSYS_PATH oneapi/registration)
set(SUBSYS_DESC "Point cloud oneAPI registration library")
set(SUBSYS_DEPS common registration oneapi_kdtree kdtree oneapi_search search oneapi_common)
string(APPEND CMAKE_CXX_FLAGS " -Wno-dtor-name")
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  "include/pcl/oneapi/registration/registration.h"
  "include/pcl/oneapi/registration/correspondence_estimation.h"
  "include/pcl/oneapi/registration/icp.h"
  "include/pcl/oneapi/registration/ia_ransac.h"
)

set(impl_incs
  "include/pcl/oneapi/registration/impl/registration.hpp"
  "include/pcl/oneapi/registration/impl/correspondence_estimation.hpp"
  "include/pcl/oneapi/registration/impl/icp.hpp"
  "include/pcl/oneapi/registration/impl/ia_ransac.hpp"
)

set(srcs
  src/correspondence_estimation.cpp
  src/icp.cpp
  src/registration.cpp
  src/ia_ransac.cpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")

find_package(TBB REQUIRED)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs} )
target_link_libraries("${LIB_NAME}" pcl_registration pcl_oneapi_kdtree pcl_kdtree pcl_oneapi_search pcl_search FLANN::FLANN flann_oneapi::flann_oneapi TBB::tbb)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"  "${CMAKE_CURRENT_SOURCE_DIR}/../utils/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
