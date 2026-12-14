
set(PCL_SUBSYSTEMS_MODULES ${PCL_SUBSYSTEMS})
list(REMOVE_ITEM PCL_SUBSYSTEMS_MODULES tools cuda_apps global_tests proctor examples)


file(GLOB PCLCONFIG_FIND_MODULES "${PCL_SOURCE_DIR}/cmake/Modules/*.cmake")
list(REMOVE_ITEM PCLCONFIG_FIND_MODULES "${PCL_SOURCE_DIR}/cmake/Modules/FindGTestSource.cmake")
install(FILES ${PCLCONFIG_FIND_MODULES} COMPONENT pcl_dev DESTINATION ${PCLCONFIG_INSTALL_DIR}/Modules)

set(PCLCONFIG_AVAILABLE_COMPONENTS)
set(PCLCONFIG_AVAILABLE_COMPONENTS_LIST)
set(PCLCONFIG_INTERNAL_DEPENDENCIES)
set(PCLCONFIG_EXTERNAL_DEPENDENCIES)
set(PCLCONFIG_OPTIONAL_DEPENDENCIES)
# oneAPI metadata is accumulated separately so the base PCLConfig (libpcl-dev)
# does not advertise oneapi_* components or require flann-oneapi.
set(PCLCONFIG_ONEAPI_AVAILABLE_COMPONENTS)
set(PCLCONFIG_ONEAPI_AVAILABLE_COMPONENTS_LIST)
set(PCLCONFIG_ONEAPI_INTERNAL_DEPENDENCIES)
set(PCLCONFIG_ONEAPI_EXTERNAL_DEPENDENCIES)
set(PCLCONFIG_ONEAPI_OPTIONAL_DEPENDENCIES)
set(PCLCONFIG_SSE_DEFINITIONS "${SSE_DEFINITIONS}")
set(PCLCONFIG_SSE_COMPILE_OPTIONS ${SSE_FLAGS})
set(PCLCONFIG_AVX_COMPILE_OPTIONS ${AVX_FLAGS})

# Eigen has a custom mechanism to guarantee aligned memory (used for everything older than C++17, see Memory.h in the Eigen project)
# If PCL is compiled with C++14 and the user project is compiled with C++17, this will lead to problems (e.g. memory allocated with the custom mechanism but freed without it)
# Defining EIGEN_HAS_CXX17_OVERALIGN=0 forces Eigen in the user project to use Eigen's custom mechanism, even in C++17 and newer.
if(${CMAKE_CXX_STANDARD} LESS 17)
  string(APPEND PCLCONFIG_SSE_DEFINITIONS " -DEIGEN_HAS_CXX17_OVERALIGN=0")
endif()

foreach(_ss ${PCL_SUBSYSTEMS_MODULES})
  PCL_GET_SUBSYS_STATUS(_status ${_ss})

  # do not include test targets
  string(REGEX MATCH "^tests_" _is_test ${_ss})

  if(_status AND NOT _is_test)
    # Route oneapi_* subsystems into separate accumulators (merged only into the
    # oneAPI config) so the base PCLConfig stays free of oneAPI dependencies.
    if(_ss MATCHES "^oneapi_")
      set(_cfg "_ONEAPI")
    else()
      set(_cfg "")
    endif()
    string(APPEND PCLCONFIG${_cfg}_AVAILABLE_COMPONENTS " ${_ss}")
    string(APPEND PCLCONFIG${_cfg}_AVAILABLE_COMPONENTS_LIST "\n# - ${_ss}")
    GET_IN_MAP(_deps PCL_SUBSYS_DEPS ${_ss})
    if(_deps)
      string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES "set(pcl_${_ss}_int_dep ")
      foreach(_dep ${_deps})
        string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES "${_dep} ")
      endforeach()
      string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES ")\n")
    endif()
    GET_IN_MAP(_ext_deps PCL_SUBSYS_EXT_DEPS ${_ss})
    if(_ext_deps)
      string(APPEND PCLCONFIG${_cfg}_EXTERNAL_DEPENDENCIES "set(pcl_${_ss}_ext_dep ")
      foreach(_ext_dep ${_ext_deps})
        string(APPEND PCLCONFIG${_cfg}_EXTERNAL_DEPENDENCIES "${_ext_dep} ")
      endforeach()
      string(APPEND PCLCONFIG${_cfg}_EXTERNAL_DEPENDENCIES ")\n")
    endif()
    GET_IN_MAP(_opt_deps PCL_SUBSYS_OPT_DEPS ${_ss})
    if(_opt_deps)
      string(APPEND PCLCONFIG${_cfg}_OPTIONAL_DEPENDENCIES "set(pcl_${_ss}_opt_dep ")
      foreach(_opt_dep ${_opt_deps})
        string(TOUPPER "WITH_${_opt_dep}" _tmp)
        string(REGEX REPLACE "-(.*)" "" _condition ${_tmp}) #libusb-1.0 case
        if(${_condition})
          string(APPEND PCLCONFIG${_cfg}_OPTIONAL_DEPENDENCIES "${_opt_dep} ")
        endif()
      endforeach()
      string(APPEND PCLCONFIG${_cfg}_OPTIONAL_DEPENDENCIES ")\n")
    endif()

    #look for subsystems
    string(TOUPPER "PCL_${_ss}_SUBSYS" PCL_SUBSYS_SUBSYS)
    if(${PCL_SUBSYS_SUBSYS})
      string(TOUPPER "PCL_${_ss}_SUBSYS_STATUS" PCL_SUBSYS_SUBSYS_STATUS)
      foreach(_sub ${${PCL_SUBSYS_SUBSYS}})
        PCL_GET_SUBSUBSYS_STATUS(_sub_status ${_ss} ${_sub})
        if(_sub_status)
          string(APPEND PCLCONFIG${_cfg}_AVAILABLE_COMPONENTS " ${_sub}")
          string(APPEND PCLCONFIG${_cfg}_AVAILABLE_COMPONENTS_LIST "\n# - ${_sub}")
          GET_IN_MAP(_deps PCL_SUBSYS_DEPS ${_ss}_${sub})
          if(_deps)
            string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES "set(pcl_${_sub}_int_dep ")
            foreach(_dep ${_deps})
              string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES "${_dep} ")
            endforeach()
            string(APPEND PCLCONFIG${_cfg}_INTERNAL_DEPENDENCIES ")\n")
          endif()
        endif()
      endforeach()
    endif()
  endif()
endforeach()

#Boost modules
set(PCLCONFIG_AVAILABLE_BOOST_MODULES "iostreams")
if(Boost_FILESYSTEM_FOUND)
  string(APPEND PCLCONFIG_AVAILABLE_BOOST_MODULES " filesystem")
endif()
if(Boost_SERIALIZATION_FOUND)
  string(APPEND PCLCONFIG_AVAILABLE_BOOST_MODULES " serialization")
endif()

configure_file("${PCL_SOURCE_DIR}/PCLConfig.cmake.in"
               "${PCL_BINARY_DIR}/PCLConfig.cmake" @ONLY)
configure_file("${PCL_SOURCE_DIR}/PCLConfigVersion.cmake.in"
               "${PCL_BINARY_DIR}/PCLConfigVersion.cmake" @ONLY)
install(FILES
        "${PCL_BINARY_DIR}/PCLConfig.cmake"
        "${PCL_BINARY_DIR}/PCLConfigVersion.cmake"
        COMPONENT pcl_dev
        DESTINATION ${PCLCONFIG_INSTALL_DIR})

if(BUILD_ONEAPI)
  set(PCL_ONEAPI_SOURCE_DIR "${PCL_SOURCE_DIR}/oneapi")
  set(PCL_ONEAPI_BINARY_DIR "${PCL_BINARY_DIR}/oneapi")
  set(PCL-ONEAPI_VERSION_MAJOR ${PCL_VERSION_MAJOR})
  set(PCL-ONEAPI_VERSION_MINOR ${PCL_VERSION_MINOR})
  set(PCL_ONEAPI_INSTALL_DIR "share/pcl-oneapi-${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}")

  # Merge the oneAPI subsystem metadata back in so PCL-ONEAPIConfig advertises the
  # oneapi_* components and their flann-oneapi dependency (only libpcl-oneapi-dev).
  string(APPEND PCLCONFIG_AVAILABLE_COMPONENTS "${PCLCONFIG_ONEAPI_AVAILABLE_COMPONENTS}")
  string(APPEND PCLCONFIG_AVAILABLE_COMPONENTS_LIST "${PCLCONFIG_ONEAPI_AVAILABLE_COMPONENTS_LIST}")
  string(APPEND PCLCONFIG_INTERNAL_DEPENDENCIES "${PCLCONFIG_ONEAPI_INTERNAL_DEPENDENCIES}")
  string(APPEND PCLCONFIG_EXTERNAL_DEPENDENCIES "${PCLCONFIG_ONEAPI_EXTERNAL_DEPENDENCIES}")
  string(APPEND PCLCONFIG_OPTIONAL_DEPENDENCIES "${PCLCONFIG_ONEAPI_OPTIONAL_DEPENDENCIES}")

  file(MAKE_DIRECTORY "${PCL_ONEAPI_BINARY_DIR}")
  configure_file("${PCL_ONEAPI_SOURCE_DIR}/PCL-ONEAPIConfig.cmake.in"
                 "${PCL_ONEAPI_BINARY_DIR}/PCL-ONEAPIConfig.cmake" @ONLY)
  configure_file("${PCL_ONEAPI_SOURCE_DIR}/PCL-ONEAPIConfigVersion.cmake.in"
                 "${PCL_ONEAPI_BINARY_DIR}/PCL-ONEAPIConfigVersion.cmake" @ONLY)
  install(FILES
          "${PCL_ONEAPI_BINARY_DIR}/PCL-ONEAPIConfig.cmake"
          "${PCL_ONEAPI_BINARY_DIR}/PCL-ONEAPIConfigVersion.cmake"
          COMPONENT pcl_oneapi_dev
          DESTINATION "${PCL_ONEAPI_INSTALL_DIR}")
  install(FILES ${PCLCONFIG_FIND_MODULES}
          COMPONENT pcl_oneapi_dev
          DESTINATION "${PCL_ONEAPI_INSTALL_DIR}/Modules")
endif()
