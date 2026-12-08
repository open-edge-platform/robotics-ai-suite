set(SUBSYS_NAME oneapi_common)
set(SUBSYS_PATH oneapi/common)
set(SUBSYS_DESC "Point cloud oneAPI common library")
set(SUBSYS_DEPS common)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")
mark_as_advanced("BUILD_${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(srcs
  src/point_types.cpp
  src/io.cpp
  src/pcl_base.cpp
  src/device_memory.cpp.dp.cpp
  src/error.cpp
  src/gpu_memory_manager.dp.cpp
  src/common.cpp
  src/PCLPointCloud2.cpp
)
set(incs
  include/pcl/oneapi/types.h
  include/pcl/oneapi/pcl_base.h
  include/pcl/oneapi/point_cloud.h
  include/pcl/oneapi/point_types.h
  include/pcl/oneapi/point_type_rgb.h
  include/pcl/oneapi/PointIndices.h
  include/pcl/oneapi/PCLPointCloud2.h
)

set(impl_incs
  include/pcl/oneapi/impl/pcl_base.hpp
)

set(common_incs
  include/pcl/oneapi/common/copy_point.h
  include/pcl/oneapi/common/io.h
  include/pcl/oneapi/common/centroid.h
  include/pcl/oneapi/common/common.h
  include/pcl/oneapi/common/sycl_queue.h
  include/pcl/oneapi/common/transforms.h
)

set(common_impl_incs
  include/pcl/oneapi/common/impl/copy_point.hpp
  include/pcl/oneapi/common/impl/io.hpp
  include/pcl/oneapi/common/impl/common.hpp
)

set(device_incs
  include/pcl/oneapi/common/device/vector_types.h
  include/pcl/oneapi/common/device/matrix_types.h
  include/pcl/oneapi/common/device/eigen.h
  include/pcl/oneapi/common/device/centroid.h
)

set(container_incs
  include/pcl/oneapi/containers/device_array.h
  include/pcl/oneapi/containers/device_memory.h
  include/pcl/oneapi/containers/gpu_memory_manager.h
  include/pcl/oneapi/containers/initialization.h
  include/pcl/oneapi/containers/kernel_containers.h
)

set(container_impl_incs
  include/pcl/oneapi/containers/impl/device_array.hpp
  include/pcl/oneapi/containers/impl/device_memory.hpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")

PCL_ADD_LIBRARY(${LIB_NAME} COMPONENT ${SUBSYS_NAME} SOURCES ${srcs} ${incs} ${impl_incs}
${common_incs} ${common_impl_incs} ${device_incs} ${container_incs} ${container_impl_incs})
target_link_libraries("${LIB_NAME}" pcl_common)
target_include_directories(${LIB_NAME} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC "${SUBSYS_DESC}")

# Install include files
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "oneapi" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "oneapi/impl" ${impl_incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${common_incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/impl" ${common_impl_incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "oneapi/containers/" ${container_incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "oneapi/containers/impl" ${container_impl_incs})
