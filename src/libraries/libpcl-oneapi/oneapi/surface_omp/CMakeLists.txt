set(SUBSYS_NAME oneapi_surface_omp)
set(SUBSYS_PATH oneapi/surface_omp)
set(SUBSYS_DESC "Point cloud surface library with OpenMP offloading")
set(SUBSYS_DEPS common search kdtree octree surface)
set(CMAKE_C_COMPILER "icx")
set(CMAKE_CXX_COMPILER "icpx")
set(CMAKE_CXX_STANDARD 17)
set(PCL_CXX_COMPILE_FEATURES cxx_std_17)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})# OPT_DEPS qhull vtk)
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(srcs
  "src/gp3.cpp"
)

set(incs
  "include/pcl/${SUBSYS_PATH}/gp3.h"
)

set(impl_incs
  "include/pcl/${SUBSYS_PATH}/impl/gp3.hpp"
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")

include_directories(
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}"
)

find_package(TBB REQUIRED)

# Enabling Intel OpenMP offloading
if(WIN32)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Qiopenmp ")
else()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fiopenmp ")
endif()
PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs})
set_target_properties(${LIB_NAME} PROPERTIES LINKER_LANGUAGE CXX)
if(WIN32)
target_link_libraries("${LIB_NAME}" msvcrt.lib)
endif()
target_link_libraries("${LIB_NAME}" TBB::tbb pcl_common pcl_search pcl_kdtree pcl_octree pcl_surface)
#target_link_libraries("${LIB_NAME}" pcl_common pcl_search pcl_kdtree pcl_octree pcl_surface)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC} PCL_DEPS ${SUBSYS_DEPS})

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${impl_incs})
