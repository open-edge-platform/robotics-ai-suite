# Package creation using CPack

###############################################################################
#find available package generators

# RPM (disabled until RedHat/Fedora users/developers need this)
#find_program(RPM_PROGRAM rpm)
#if(EXISTS ${RPM_PROGRAM})
#  list(APPEND CPACK_GENERATOR "RPM")
#endif()

set(_pcl_changelog_upstream "${PCL_VERSION_PRETTY}+oneapi")
set(_pcl_changelog_release "1")
set(_pcl_debian_changelog "${PCL_SOURCE_DIR}/debian/changelog")
if(EXISTS "${_pcl_debian_changelog}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pcl_debian_changelog}")
  file(STRINGS "${_pcl_debian_changelog}" _pcl_changelog_first_line LIMIT_COUNT 1)
  if(_pcl_changelog_first_line MATCHES "^[^ ]+ \\(([^)]+)\\)")
    set(_pcl_changelog_version "${CMAKE_MATCH_1}")
    if(_pcl_changelog_version MATCHES "^(.*)-([^-]+)$")
      set(_pcl_changelog_upstream "${CMAKE_MATCH_1}")
      set(_pcl_changelog_release "${CMAKE_MATCH_2}")
    endif()
  endif()
endif()

set(PCL_PACKAGE_RELEASE
    ""
    CACHE STRING "Native package release override (defaults to debian/changelog revision)")
set(PCL_PACKAGE_VERSION_SUFFIX
    ""
    CACHE STRING "Optional suffix appended to the native package release")
set(PCL_PACKAGE_CONTACT
    "ECI Maintainer <eci.maintainer@intel.com>"
    CACHE STRING "Native package maintainer")

if(PCL_PACKAGE_RELEASE STREQUAL "")
  set(_pcl_effective_package_release "${_pcl_changelog_release}${PCL_PACKAGE_VERSION_SUFFIX}")
else()
  set(_pcl_effective_package_release "${PCL_PACKAGE_RELEASE}${PCL_PACKAGE_VERSION_SUFFIX}")
endif()

set(CPACK_PACKAGE_VERSION "${PCL_VERSION_PRETTY}")
set(CPACK_PACKAGE_VERSION_MAJOR "${PCL_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${PCL_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${PCL_VERSION_PATCH}")
set(CPACK_PACKAGE_CONFIG_INSTALL_DIR ${PCLCONFIG_INSTALL_DIR})
set(CPACK_DEBIAN_PACKAGE_VERSION "${_pcl_changelog_upstream}-${_pcl_effective_package_release}")
set(CPACK_RPM_PACKAGE_VERSION "${_pcl_changelog_upstream}")
string(REPLACE "-" "_" PCL_RPM_PACKAGE_RELEASE "${_pcl_effective_package_release}")
set(CPACK_RPM_PACKAGE_RELEASE "${PCL_RPM_PACKAGE_RELEASE}")

# DEB
if(NOT DEFINED CPACK_GENERATOR)
  set(CPACK_GENERATOR "TGZ")
  if("${CMAKE_SYSTEM}" MATCHES "Linux")
    list(APPEND CPACK_GENERATOR "DEB")
  endif()
elseif("${CMAKE_SYSTEM}" MATCHES "Linux" AND NOT "DEB" IN_LIST CPACK_GENERATOR)
  list(APPEND CPACK_GENERATOR "DEB")
endif()
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING IGNORE)

# NSIS
if(WIN32)
  list(APPEND CPACK_GENERATOR "NSIS")
  if(CMAKE_CL_64)
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
    set(win_system_name win64)
  else()
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES32")
    set(win_system_name win32)
  endif()
  set(CPACK_NSIS_PACKAGE_NAME "${PROJECT_NAME}-${PCL_VERSION_PRETTY}")
  if(BUILD_all_in_one_installer)
    set(CPACK_NSIS_PACKAGE_NAME "${PROJECT_NAME}-${PCL_VERSION_PRETTY}-AllInOne")
  endif()
  if(MSVC_VERSION EQUAL 1900)
    string(APPEND CPACK_NSIS_PACKAGE_NAME "-msvc2015-${win_system_name}")
  elseif(MSVC_VERSION MATCHES "^191[0-9]$")
    string(APPEND CPACK_NSIS_PACKAGE_NAME "-msvc2017-${win_system_name}")
  elseif(MSVC_VERSION MATCHES "^192[0-9]$")
    string(APPEND CPACK_NSIS_PACKAGE_NAME "-msvc2019-${win_system_name}")
  elseif(MSVC_VERSION MATCHES "^193[0-9]$")
    string(APPEND CPACK_NSIS_PACKAGE_NAME "-msvc2022-${win_system_name}")
  else()
    string(APPEND CPACK_NSIS_PACKAGE_NAME "-${win_system_name}")
  endif()
  set(CPACK_PACKAGE_FILE_NAME ${CPACK_NSIS_PACKAGE_NAME})
  # force CPACK_PACKAGE_INSTALL_REGISTRY_KEY because of a known limitation in cmake/cpack to be fixed in next releases
  # http://public.kitware.com/Bug/view.php?id=9094
  # This is to allow a 32bit and a 64bit of PCL to get installed on one system
  set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "${PROJECT_NAME} ${PCL_VERSION_PRETTY} ${win_system_name}")
endif()

# dpkg
if(APPLE)
  find_program(PACKAGE_MAKER_PROGRAM PackageMaker
               HINTS /Developer/Applications/Utilities)
  if(EXISTS ${PACKAGE_MAKER_PROGRAM})
    list(APPEND CPACK_GENERATOR "PackageMaker")
  endif()
endif()

# By default, do not warn when built on machines using only VS Express:
if(NOT DEFINED CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_NO_WARNINGS)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_NO_WARNINGS ON)
endif()
include(InstallRequiredSystemLibraries)

set(PCL_CPACK_CFG_FILE "${PCL_BINARY_DIR}/cpack_options.cmake")

set(PCL_HEADER_ONLY_COMPONENTS 2d cuda_common geometry gpu_tracking modeler in_hand_scanner point_cloud_editor cloud_composer oneapi_utils)

# Floor-pin a Debian dependency to the Intel oneAPI runtime package version found
# in the build environment; the SONAME already bounds ABI so no upper bound is set.
function(pcl_oneapi_runtime_dep _out_var _package)
    set(_fallback "${_package} (>= 2026.0.0)")
    find_program(DPKG_QUERY_EXECUTABLE dpkg-query)
    if(NOT DPKG_QUERY_EXECUTABLE)
        set(${_out_var} "${_fallback}" PARENT_SCOPE)
        return()
    endif()
    execute_process(
        COMMAND ${DPKG_QUERY_EXECUTABLE} -W "-f=\${Version}" ${_package}
        OUTPUT_VARIABLE _version
        RESULT_VARIABLE _query_result
        ERROR_QUIET)
    if(NOT _query_result EQUAL 0 OR _version STREQUAL "")
        set(${_out_var} "${_fallback}" PARENT_SCOPE)
        return()
    endif()
    string(REGEX REPLACE "-[^-]*$" "" _version "${_version}")
    set(${_out_var} "${_package} (>= ${_version})" PARENT_SCOPE)
endfunction()

function(pcl_oneapi_rpm_runtime_dep _out_var _package)
    set(_fallback "${_package} >= 2026.0.0")
    find_program(RPM_EXECUTABLE rpm)
    if(NOT RPM_EXECUTABLE)
        set(${_out_var} "${_fallback}" PARENT_SCOPE)
        return()
    endif()
    execute_process(
        COMMAND ${RPM_EXECUTABLE} -q --qf "%{VERSION}" ${_package}
        OUTPUT_VARIABLE _version
        RESULT_VARIABLE _query_result
        ERROR_QUIET)
    if(NOT _query_result EQUAL 0 OR _version STREQUAL "")
        set(${_out_var} "${_fallback}" PARENT_SCOPE)
        return()
    endif()
    set(${_out_var} "${_package} >= ${_version}" PARENT_SCOPE)
endfunction()

###############################################################################
# Make the CPack input file.
macro(PCL_MAKE_CPACK_INPUT)
    set(_cpack_cfg_in "${PCL_SOURCE_DIR}/cmake/cpack_options.cmake.in")
    set(${_var} "${${_var}}\nset(CPACK_COMPONENT_GROUP_PCL_DESCRIPTION \"PCL headers and libraries\")\n")

    # Prepare the components list
    set(PCL_CPACK_COMPONENTS)
    PCL_CPACK_MAKE_COMPS_OPTS(PCL_CPACK_COMPONENTS "${_comps}")

    # add documentation
    if(WITH_DOCS)
        string(APPEND CPACK_COMPONENTS_ALL " doc")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_DOC_GROUP \"PCL\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_DOC_DISPLAY_NAME \"Documentation\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_DOC_DESCRIPTION \"API documentation and tutorials\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_DOC_PACKAGE_NAME \"libpcl-doc\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_DOC_PACKAGE_NAME \"pcl-doc\")\n")
    endif()
    # add PCL dev (libpcl-dev)
    string(APPEND CPACK_COMPONENTS_ALL " pcl_dev")
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_DEV_GROUP \"PCL\")\n")
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_DEV_DISPLAY_NAME \"PCL Development Files\")\n")
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_DEV_DESCRIPTION \"Point Cloud Library (PCL) development files: headers, libraries, and CMake scripts\")\n")
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_DEV_PACKAGE_NAME \"libpcl-dev\")\n")
    # Consumers' find_package(VTK) needs the Qt OpenGL dev files VTK was built against
    if(TARGET Qt6::OpenGL)
        set(_pcl_dev_qt_dep ", qt6-base-dev")
    elseif(TARGET Qt5::OpenGL)
        set(_pcl_dev_qt_dep ", libqt5opengl5-dev")
    else()
        set(_pcl_dev_qt_dep "")
    endif()
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_DEV_PACKAGE_DEPENDS \"libboost-all-dev, libeigen3-dev, libflann-dev, libvtk9-dev${_pcl_dev_qt_dep}\")\n")
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_DEV_PACKAGE_NAME \"pcl-devel\")\n")

    # Intel oneAPI runtime has no shlibs metadata so dpkg-shlibdeps skips it;
    # declare it on the common anchor that every PCL library depends on.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "IntelLLVM")
        pcl_oneapi_runtime_dep(_pcl_common_runtime_dep intel-oneapi-runtime-compilers)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_COMMON_PACKAGE_DEPENDS \"${_pcl_common_runtime_dep}\")\n")
        pcl_oneapi_rpm_runtime_dep(_pcl_common_rpm_runtime_dep intel-oneapi-runtime-compilers)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_COMMON_PACKAGE_REQUIRES \"${_pcl_common_rpm_runtime_dep}\")\n")
    endif()

    # Collect runtime components for dev dependencies
    set(_pcl_dev_deps)
    set(_pcl_dev_rpm_requires "boost-devel" "eigen3-devel" "flann-devel" "vtk-devel")
    set(_pcl_oneapi_dev_deps "pcl_dev")
    set(_pcl_oneapi_dev_rpm_requires "pcl-devel = ${CPACK_RPM_PACKAGE_VERSION}-${PCL_RPM_PACKAGE_RELEASE}" "flann-oneapi-devel")
    foreach(_ss ${PCL_CPACK_SUBSYSTEMS})
        PCL_GET_SUBSYS_STATUS(_status ${_ss})
        if(_status AND NOT _ss MATCHES "^(tests_|benchmarks|global_tests)")
            list(FIND PCL_HEADER_ONLY_COMPONENTS ${_ss} _is_header_only)
            if(_is_header_only EQUAL -1)
                string(REPLACE "_" "-" _pkg_component "${_ss}")
                if(_ss MATCHES "^oneapi_")
                    if(NOT _ss MATCHES "fuzzer")
                        list(APPEND _pcl_oneapi_dev_deps "pcl_${_ss}")
                        list(APPEND _pcl_oneapi_dev_rpm_requires "pcl-${_pkg_component} = ${CPACK_RPM_PACKAGE_VERSION}-${PCL_RPM_PACKAGE_RELEASE}")
                    endif()
                else()
                    list(APPEND _pcl_dev_deps "pcl_${_ss}")
                    if(_pkg_component STREQUAL "tools")
                        list(APPEND _pcl_dev_rpm_requires "pcl-tools = ${CPACK_RPM_PACKAGE_VERSION}-${PCL_RPM_PACKAGE_RELEASE}")
                    else()
                        list(APPEND _pcl_dev_rpm_requires "pcl-${_pkg_component} = ${CPACK_RPM_PACKAGE_VERSION}-${PCL_RPM_PACKAGE_RELEASE}")
                    endif()
                endif()
            endif()
        endif()
    endforeach()
    string(REPLACE ";" " " _pcl_dev_deps_str "${_pcl_dev_deps}")
    string(REPLACE ";" " " _pcl_oneapi_dev_deps_str "${_pcl_oneapi_dev_deps}")
    string(REPLACE ";" ", " _pcl_dev_rpm_requires_str "${_pcl_dev_rpm_requires}")
    string(REPLACE ";" ", " _pcl_oneapi_dev_rpm_requires_str "${_pcl_oneapi_dev_rpm_requires}")
    if(_pcl_dev_deps_str)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_DEV_DEPENDS ${_pcl_dev_deps_str})\n")
    endif()
    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_DEV_PACKAGE_REQUIRES \"${_pcl_dev_rpm_requires_str}\")\n")

    if(BUILD_ONEAPI)
        string(APPEND CPACK_COMPONENTS_ALL " pcl_oneapi_dev")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_ONEAPI_DEV_GROUP \"PCL\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_ONEAPI_DEV_DISPLAY_NAME \"PCL oneAPI Development Files\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_ONEAPI_DEV_DESCRIPTION \"Point Cloud Library (PCL) Intel oneAPI acceleration development files: headers, libraries, and CMake scripts\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_ONEAPI_DEV_PACKAGE_NAME \"libpcl-oneapi-dev\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_ONEAPI_DEV_PACKAGE_DEPENDS \"libflann-oneapi-dev (>= 1.9.2-5)\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_ONEAPI_KDTREE_PACKAGE_DEPENDS \"libflann-oneapi1.9 (>= 1.9.2-5)\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_ONEAPI_DEV_PACKAGE_NAME \"pcl-oneapi-devel\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_ONEAPI_DEV_PACKAGE_REQUIRES \"${_pcl_oneapi_dev_rpm_requires_str}\")\n")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_ONEAPI_KDTREE_PACKAGE_REQUIRES \"flann-oneapi\")\n")
        pcl_oneapi_runtime_dep(_pcl_oneapi_common_runtime_dep intel-oneapi-runtime-dpcpp-cpp)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_DEBIAN_PCL_ONEAPI_COMMON_PACKAGE_DEPENDS \"${_pcl_oneapi_common_runtime_dep}\")\n")
        pcl_oneapi_rpm_runtime_dep(_pcl_oneapi_common_rpm_runtime_dep intel-oneapi-runtime-dpcpp-cpp)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_RPM_PCL_ONEAPI_COMMON_PACKAGE_REQUIRES \"${_pcl_oneapi_common_rpm_runtime_dep}\")\n")
        if(_pcl_oneapi_dev_deps_str)
            string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_PCL_ONEAPI_DEV_DEPENDS ${_pcl_oneapi_dev_deps_str})\n")
        endif()
    endif()

    # add 3rdParty libs
    if(BUILD_all_in_one_installer)
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_GROUP_THIRDPARTY_DISPLAY_NAME \"3rd Party Libraries\")")
        string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_GROUP_THIRDPARTY_DESCRIPTION \"3rd Party Libraries\")")
        foreach(dep ${PCL_3RDPARTY_COMPONENTS})
            string(TOUPPER ${dep} DEP)
            string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENT_${DEP}_GROUP \"ThirdParty\")")
            string(APPEND CPACK_COMPONENTS_ALL " ${dep}")
        endforeach()
    endif()

    string(APPEND PCL_CPACK_COMPONENTS "\nset(CPACK_COMPONENTS_ALL${CPACK_COMPONENTS_ALL})\n")
    configure_file(${_cpack_cfg_in} ${PCL_CPACK_CFG_FILE} @ONLY)
endmacro()


macro(PCL_CPACK_MAKE_COMPS_OPTS _var _current)
    set(_comps_list)
    set(PCL_CPACK_SUBSYSTEMS ${PCL_SUBSYSTEMS})
    list(REMOVE_ITEM PCL_CPACK_SUBSYSTEMS global_tests examples ${PCL_HEADER_ONLY_COMPONENTS})
    foreach(_ss ${PCL_CPACK_SUBSYSTEMS})
        PCL_GET_SUBSYS_STATUS(_status ${_ss})
        if(_status)
            string(APPEND _comps_list " pcl_${_ss}")
            PCL_CPACK_ADD_COMP_INFO(${_var} ${_ss})
        endif()
    endforeach()
    set(CPACK_COMPONENTS_ALL ${_comps_list})
endmacro()


macro(PCL_CPACK_ADD_COMP_INFO _var _ss)
    string(TOUPPER "${_ss}" _comp_name)
    set(${_var}
        "${${_var}}set(CPACK_COMPONENT_PCL_${_comp_name}_DISPLAY_NAME \"${_ss}\")\n")
    GET_IN_MAP(_desc PCL_SUBSYS_DESC ${_ss})
    set(${_var}
        "${${_var}}set(CPACK_COMPONENT_PCL_${_comp_name}_DESCRIPTION \"${_desc}\")\n")
    set(_deps_str)
    GET_IN_MAP(_deps PCL_SUBSYS_DEPS ${_ss})
    foreach(_dep ${_deps})
        list(FIND PCL_HEADER_ONLY_COMPONENTS ${_dep} _is_header_only)
        if(_is_header_only EQUAL -1)
            string(APPEND _deps_str " pcl_${_dep}")
        endif()
    endforeach()
    if(_deps_str)
        set(${_var}
            "${${_var}}set(CPACK_COMPONENT_PCL_${_comp_name}_DEPENDS ${_deps_str})\n")
    endif()
    set(${_var}
        "${${_var}}set(CPACK_COMPONENT_PCL_${_comp_name}_GROUP \"PCL\")\n")

    if(NOT DEFINED PCL_SOVERSION)
        set(PCL_SOVERSION "${PCL_VERSION_MAJOR}.${PCL_VERSION_MINOR}")
    endif()
    string(REPLACE "_" "-" _pkg_component "${_ss}")
    if(_pkg_component MATCHES "^oneapi-(.*)")
        set(_deb_pkg_name "libpcl-oneapi-${CMAKE_MATCH_1}${PCL_SOVERSION}")
        set(_rpm_pkg_name "pcl-oneapi-${CMAKE_MATCH_1}")
    elseif(_pkg_component STREQUAL "tools")
        set(_deb_pkg_name "pcl-tools")
        set(_rpm_pkg_name "pcl-tools")
    elseif(_pkg_component STREQUAL "doc")
        set(_deb_pkg_name "libpcl-doc")
        set(_rpm_pkg_name "pcl-doc")
    else()
        set(_deb_pkg_name "libpcl-${_pkg_component}${PCL_SOVERSION}")
        set(_rpm_pkg_name "pcl-${_pkg_component}")
    endif()
    set(${_var}
        "${${_var}}set(CPACK_DEBIAN_PCL_${_comp_name}_PACKAGE_NAME \"${_deb_pkg_name}\")\n")
    set(${_var}
        "${${_var}}set(CPACK_RPM_PCL_${_comp_name}_PACKAGE_NAME \"${_rpm_pkg_name}\")\n")
endmacro()

