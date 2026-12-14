set(SUBSYS_NAME tests_oneapi_kdtree)
set(SUBSYS_DESC "Point cloud library OneAPI kdtree module unit tests")
PCL_SET_TEST_DEPENDENCIES(SUBSYS_DEPS oneapi_kdtree oneapi_common)

set(DEFAULT ON)
set(build TRUE)
PCL_SUBSYS_OPTION(build "${SUBSYS_NAME}" "${SUBSYS_DESC}" ${DEFAULT} "${REASON}")
PCL_SUBSYS_DEPEND(build NAME "${SUBSYS_NAME}" DEPS ${SUBSYS_DEPS} OPT_DEPS ${OPT_DEPS})

if(NOT build)
  return()
endif()

PCL_ADD_TEST (oneapi_kdtree_kdtree test_oneapi_kdtree
              FILES test_oneapi_kdtree.cpp
              LINK_WITH pcl_gtest pcl_oneapi_kdtree pcl_oneapi_common)
