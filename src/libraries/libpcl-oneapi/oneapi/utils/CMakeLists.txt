set(SUBSYS_NAME oneapi_utils)
set(SUBSYS_PATH oneapi/utils)
set(SUBSYS_DESC "Point cloud oneAPI utility library")
set(SUBSYS_DEPS oneapi_common)

set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ON)
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})
PCL_SET_SUBSYS_INCLUDE_DIR("${SUBSYS_NAME}" "${SUBSYS_PATH}")
PCL_ADD_DOC("${SUBSYS_NAME}")

if(NOT build)
  return()
endif()

set(incs
  include/pcl/oneapi/utils/common.h
  include/pcl/oneapi/utils/double_buffer.hpp
  include/pcl/oneapi/utils/sycl_compat.hpp
  include/pcl/oneapi/utils/safe_call.hpp
  include/pcl/oneapi/utils/segmented_sort.h
)

set(device_incs
  include/pcl/oneapi/utils/device/algorithm.hpp
  include/pcl/oneapi/utils/device/funcattrib.hpp
  include/pcl/oneapi/utils/device/static_check.hpp
  include/pcl/oneapi/utils/device/vector_math.hpp
  include/pcl/oneapi/utils/device/warp.hpp
)

set(sort_incs
  include/pcl/oneapi/utils/device/sort/agent_radix_sort_downsweep.hpp
  include/pcl/oneapi/utils/device/sort/agent_radix_sort_upsweep.hpp
  include/pcl/oneapi/utils/device/sort/agent_segmented_radix_sort.hpp
  include/pcl/oneapi/utils/device/sort/block_exchange.hpp
  include/pcl/oneapi/utils/device/sort/block_load.hpp
  include/pcl/oneapi/utils/device/sort/block_radix_rank.hpp
  include/pcl/oneapi/utils/device/sort/block_radix_sort.hpp
  include/pcl/oneapi/utils/device/sort/block_raking_layout.hpp
  include/pcl/oneapi/utils/device/sort/block_scan.hpp
  include/pcl/oneapi/utils/device/sort/block_scan_raking.hpp
  include/pcl/oneapi/utils/device/sort/block_store.hpp
  include/pcl/oneapi/utils/device/sort/device_double_buffer.hpp
  include/pcl/oneapi/utils/device/sort/radix_rank_sort_operations.hpp
  include/pcl/oneapi/utils/device/sort/thread_reduce.hpp
  include/pcl/oneapi/utils/device/sort/thread_scan.hpp
  include/pcl/oneapi/utils/device/sort/util_type.hpp
)

set(LIB_NAME "pcl_${SUBSYS_NAME}")
add_library(${LIB_NAME} INTERFACE)
target_compile_features(${LIB_NAME} INTERFACE ${PCL_CXX_COMPILE_FEATURES})
target_link_libraries(${LIB_NAME} INTERFACE pcl_oneapi_common TBB::tbb)
target_include_directories(${LIB_NAME} INTERFACE
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${INCLUDE_INSTALL_DIR}>")

PCL_MAKE_PKGCONFIG(${LIB_NAME} COMPONENT ${SUBSYS_NAME} DESC ${SUBSYS_DESC}
  PCL_DEPS ${SUBSYS_DEPS} HEADER_ONLY)

PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}" ${incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/device" ${device_incs})
PCL_ADD_INCLUDES("${SUBSYS_NAME}" "${SUBSYS_PATH}/device/sort" ${sort_incs})