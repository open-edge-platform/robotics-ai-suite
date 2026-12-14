set(SUBSYS_NAME oneapi_features)
set(SUBSYS_PATH oneapi/features)
set(SUBSYS_DESC "Point cloud oneAPI features library")
set(SUBSYS_DEPS common oneapi_common oneapi_search kdtree search)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(srcs
  src/normal_3d.cpp
)

set(incs
  include/pcl/oneapi/features/feature.h
  include/pcl/oneapi/features/normal_3d.h
)

set(impl_incs_release
  include/pcl/oneapi/features/impl/feature.hpp
)


set(impl_incs
  include/pcl/oneapi/features/impl/normal_3d.hpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")

PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs})
target_link_libraries("${LIB_NAME}" pcl_common pcl_oneapi_common pcl_oneapi_kdtree pcl_oneapi_search pcl_search FLANN::FLANN flann_oneapi::flann_oneapi)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/../utils/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs_release})
