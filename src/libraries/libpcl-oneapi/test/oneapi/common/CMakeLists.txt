set(SUBSYS_NAME tests_oneapi_common)
set(SUBSYS_DESC "Point cloud library oneAPI common unit tests")
set(SUBSYS_DEPS oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST(oneapi_common_memory test_oneapi_common_memory
             FILES test_oneapi_common_memory.cpp
             LINK_WITH pcl_gtest pcl_oneapi_common)