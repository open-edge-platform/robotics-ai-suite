include_guard(GLOBAL)

set(FLANN_PACKAGE_RELEASE
    "5"
    CACHE STRING "Native package release")
set(FLANN_PACKAGE_CONTACT
    "ECI Maintainer <eci.maintainer@intel.com>"
    CACHE STRING "Native package maintainer")
set(FLANN_DEBIAN_RUNTIME_DEPENDS
    "intel-oneapi-compiler-dpcpp-cpp-runtime, intel-oneapi-tbb"
    CACHE STRING "Debian runtime package dependencies")
set(FLANN_DEBIAN_DEVELOPMENT_DEPENDS
    "libflann-dev (>= 1.9.1), libflann-dev (<< 1.10), intel-oneapi-compiler-dpcpp-cpp, intel-oneapi-libdpstd-devel, intel-oneapi-tbb-devel"
    CACHE STRING "Debian development package dependencies")
set(FLANN_RPM_RUNTIME_REQUIRES
    "intel-oneapi-compiler-dpcpp-cpp-runtime, intel-oneapi-tbb"
    CACHE STRING "RPM runtime package dependencies")
set(FLANN_RPM_DEVELOPMENT_REQUIRES
    "flann-devel >= 1.9.1, flann-devel < 1.10, intel-oneapi-compiler-dpcpp-cpp, intel-oneapi-libdpstd-devel, intel-oneapi-tbb-devel"
    CACHE STRING "RPM development package dependencies")

set(CPACK_GENERATOR "TGZ")
set(CPACK_PACKAGE_NAME "flann-oneapi")
set(CPACK_PACKAGE_VENDOR "FLANN contributors and Intel Corporation")
set(CPACK_PACKAGE_CONTACT "${FLANN_PACKAGE_CONTACT}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Fast approximate nearest-neighbor search with Intel oneAPI acceleration")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/flann-lib/flann")
set(CPACK_PACKAGE_VERSION "${FLANN_VERSION}")
set(CPACK_PACKAGE_VERSION_MAJOR "${FLANN_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${FLANN_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${FLANN_VERSION_PATCH}")
set(CPACK_PACKAGE_FILE_NAME
    "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${FLANN_PACKAGE_RELEASE}-${CMAKE_SYSTEM_PROCESSOR}"
)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/COPYING")
set(CPACK_RESOURCE_FILE_README "${CMAKE_SOURCE_DIR}/README.md")
set(CPACK_COMPONENTS_ALL oneapi_runtime oneapi_development)
set(CPACK_COMPONENTS_GROUPING IGNORE)
set(CPACK_COMPONENT_ONEAPI_RUNTIME_DISPLAY_NAME "FLANN oneAPI runtime")
set(CPACK_COMPONENT_ONEAPI_DEVELOPMENT_DISPLAY_NAME "FLANN oneAPI development")
set(CPACK_COMPONENT_ONEAPI_DEVELOPMENT_DEPENDS oneapi_runtime)

set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_ARCHIVE_ONEAPI_RUNTIME_FILE_NAME
    "flann-oneapi-${CPACK_PACKAGE_VERSION}-${FLANN_PACKAGE_RELEASE}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_ARCHIVE_ONEAPI_DEVELOPMENT_FILE_NAME
    "flann-oneapi-devel-${CPACK_PACKAGE_VERSION}-${FLANN_PACKAGE_RELEASE}-${CMAKE_SYSTEM_PROCESSOR}"
)

set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
if(NOT DEFINED CPACK_DEBIAN_PACKAGE_ARCHITECTURE)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
    endif()
endif()
set(CPACK_DEBIAN_PACKAGE_VERSION "${FLANN_VERSION}-${FLANN_PACKAGE_RELEASE}")
set(CPACK_DEBIAN_PACKAGE_SECTION "libs")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_ONEAPI_RUNTIME_PACKAGE_NAME "libflann-oneapi1.9")
set(CPACK_DEBIAN_ONEAPI_RUNTIME_FILE_NAME "DEB-DEFAULT")
set(CPACK_DEBIAN_ONEAPI_RUNTIME_PACKAGE_DEPENDS "${FLANN_DEBIAN_RUNTIME_DEPENDS}")
set(CPACK_DEBIAN_ONEAPI_DEVELOPMENT_PACKAGE_NAME "libflann-oneapi-dev")
set(CPACK_DEBIAN_ONEAPI_DEVELOPMENT_FILE_NAME "DEB-DEFAULT")
set(CPACK_DEBIAN_ONEAPI_DEVELOPMENT_PACKAGE_SECTION "libdevel")
set(CPACK_DEBIAN_ONEAPI_DEVELOPMENT_PACKAGE_DEPENDS
    "libflann-oneapi1.9 (= ${FLANN_VERSION}-${FLANN_PACKAGE_RELEASE}), ${FLANN_DEBIAN_DEVELOPMENT_DEPENDS}"
)

string(REPLACE "-" "_" FLANN_RPM_PACKAGE_RELEASE "${FLANN_PACKAGE_RELEASE}")
set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_RPM_FILE_NAME "RPM-DEFAULT")
set(CPACK_RPM_PACKAGE_RELEASE "${FLANN_RPM_PACKAGE_RELEASE}")
set(CPACK_RPM_PACKAGE_LICENSE "BSD-3-Clause")
set(CPACK_RPM_PACKAGE_GROUP "Development/Libraries")
set(CPACK_RPM_PACKAGE_AUTOREQ ON)
set(CPACK_RPM_ONEAPI_RUNTIME_PACKAGE_NAME "flann-oneapi")
set(CPACK_RPM_ONEAPI_RUNTIME_FILE_NAME "RPM-DEFAULT")
set(CPACK_RPM_ONEAPI_RUNTIME_PACKAGE_REQUIRES "${FLANN_RPM_RUNTIME_REQUIRES}")
set(CPACK_RPM_ONEAPI_DEVELOPMENT_PACKAGE_NAME "flann-oneapi-devel")
set(CPACK_RPM_ONEAPI_DEVELOPMENT_FILE_NAME "RPM-DEFAULT")
set(CPACK_RPM_ONEAPI_DEVELOPMENT_PACKAGE_REQUIRES
    "flann-oneapi = ${FLANN_VERSION}-${FLANN_RPM_PACKAGE_RELEASE}, ${FLANN_RPM_DEVELOPMENT_REQUIRES}"
)

if(NOT CMAKE_SCRIPT_MODE_FILE)
    install(
        FILES "${CMAKE_SOURCE_DIR}/COPYING"
        DESTINATION "share/doc/libflann-oneapi1.9"
        COMPONENT oneapi_runtime)
    install(
        FILES "${CMAKE_SOURCE_DIR}/README.md"
        DESTINATION "share/doc/libflann-oneapi-dev"
        COMPONENT oneapi_development)

    if(EXISTS "${CMAKE_SOURCE_DIR}/src/cpp/debian/changelog")
        install(
            FILES "${CMAKE_SOURCE_DIR}/src/cpp/debian/changelog"
            DESTINATION "share/doc/libflann-oneapi1.9"
            RENAME "changelog.Debian"
            COMPONENT oneapi_runtime)
        install(
            FILES "${CMAKE_SOURCE_DIR}/src/cpp/debian/changelog"
            DESTINATION "share/doc/libflann-oneapi-dev"
            RENAME "changelog.Debian"
            COMPONENT oneapi_development)
    endif()
endif()
