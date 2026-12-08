set(SUBSYS_NAME flann_oneapi)
set(SUBSYS_STATIC_NAME flann_oneapi_static)

if(NOT (BUILD_DPCPP_LIB))
    return()
endif()

if(CMAKE_SYSTEM_NAME MATCHES "Linux")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
if(NOT DPCPP_COMPILE_TARGET)
    set(DPCPP_COMPILE_TARGET
        "jit"
        CACHE
            STRING
            "Kernel compilation mode: {jit, cpu, fpga-emu, skl, kbl, cfl, icllp, tgllp, Gen9, Gen11, Gen12LP, ...}"
    )
endif()

if(DPCPP_COMPILE_TARGET MATCHES jit)
    set(DPCPP_TARGET_OPTIONS)
elseif(DPCPP_COMPILE_TARGET MATCHES cpu)
    set(DPCPP_TARGET_OPTIONS -fsycl-targets=spir64_x86_64-unknown-linux-sycldevice)
elseif(DPCPP_COMPILE_TARGET MATCHES fpga-emu)
    set(DPCPP_TARGET_OPTIONS -fsycl-targets=spir64_fpga-unknown-linux-sycldevice)
else()
    set(DPCPP_TARGET_OPTIONS -fsycl-targets=spir64_gen-unknown-linux-sycldevice -Xs
                             "-device ${DPCPP_COMPILE_TARGET}")
endif()
message(STATUS "DPCPP_COMPILE_TARGET is '${DPCPP_COMPILE_TARGET}'")

find_package(TBB REQUIRED)
find_package(oneDPL CONFIG REQUIRED)
get_target_property(FLANN_ONEDPL_INCLUDE_DIRS oneDPL INTERFACE_INCLUDE_DIRECTORIES)
foreach(FLANN_ONEDPL_INCLUDE_DIR IN LISTS FLANN_ONEDPL_INCLUDE_DIRS)
    list(APPEND FLANN_ONEDPL_COMPILE_OPTIONS "SHELL:-isystem ${FLANN_ONEDPL_INCLUDE_DIR}")
endforeach()

include(CheckCXXCompilerFlag)
check_cxx_compiler_flag("-fsycl" FLANN_HAS_FSYCL)
if(NOT FLANN_HAS_FSYCL)
    message(FATAL_ERROR "BUILD_DPCPP_LIB requires a C++ compiler with -fsycl support")
endif()

add_library(${SUBSYS_NAME} SHARED kdtree_dpcpp_3d_index.dp.cpp device_memory.cpp.dp.cpp)

target_compile_features(${SUBSYS_NAME} PUBLIC cxx_std_17)
target_compile_definitions(${SUBSYS_NAME} PUBLIC FLANN_USE_DPCPP)
target_compile_options(${SUBSYS_NAME} PRIVATE -fsycl ${DPCPP_TARGET_OPTIONS}
                                              ${FLANN_ONEDPL_COMPILE_OPTIONS})
target_link_options(${SUBSYS_NAME} PRIVATE -fsycl ${DPCPP_TARGET_OPTIONS})
target_include_directories(
    ${SUBSYS_NAME} PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../../>
                          $<INSTALL_INTERFACE:include/flann-oneapi>)
target_link_libraries(${SUBSYS_NAME} PUBLIC TBB::tbb oneDPL $<INSTALL_INTERFACE:flann::flann_cpp>)

set_target_properties(
    ${SUBSYS_NAME}
    PROPERTIES VERSION ${FLANN_VERSION}
               SOVERSION ${FLANN_SOVERSION}
               DEFINE_SYMBOL FLANN_ONEAPI_EXPORTS)

if(WIN32)
    set_target_properties(${SUBSYS_NAME} PROPERTIES VS_PLATFORM_TOOLSET
                                                    "Intel(R) oneAPI DPC++ Compiler 2023")
    set_target_properties(${SUBSYS_NAME} PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS YES)
else()
    set(PKG_DPCPP_DESC
        "DPC++ Intel(R) oneapi enabled Fast Library for Approximate Nearest Neighbors")
    set(pkg_conf_file ${CMAKE_CURRENT_BINARY_DIR}/flann-oneapi.pc)
    configure_file(flann-oneapi.pc.in ${pkg_conf_file} @ONLY)
    install(
        FILES ${pkg_conf_file}
        DESTINATION ${FLANN_LIB_INSTALL_DIR}/pkgconfig/
        COMPONENT oneapi_development)
endif(WIN32)

add_custom_target(
    build ALL
    DEPENDS ${SUBSYS_NAME}
    WORKING_DIRECTORY ${CMAKE_PROJECT_DIR})

add_custom_target(
    run
    COMMAND ../${SUBSYS_NAME}
    DEPENDS build
    WORKING_DIRECTORY ${CMAKE_PROJECT_DIR})
install(
    TARGETS ${SUBSYS_NAME}
    EXPORT ${oneapi_targets_export_name}
    RUNTIME DESTINATION bin COMPONENT oneapi_runtime
    LIBRARY DESTINATION ${FLANN_LIB_INSTALL_DIR}
            COMPONENT oneapi_runtime
            NAMELINK_COMPONENT oneapi_development
    ARCHIVE DESTINATION ${FLANN_LIB_INSTALL_DIR} COMPONENT oneapi_development)

install(
    DIRECTORY ./
    DESTINATION include/flann-oneapi/flann/algorithms/dpcpp
    COMPONENT oneapi_development
    FILES_MATCHING
    PATTERN "*.h"
    PATTERN "*.hpp")

add_library(${SUBSYS_STATIC_NAME} kdtree_dpcpp_3d_index.dp.cpp device_memory.cpp.dp.cpp)

target_compile_features(${SUBSYS_STATIC_NAME} PUBLIC cxx_std_17)
target_compile_definitions(
    ${SUBSYS_STATIC_NAME}
    PUBLIC FLANN_USE_DPCPP
    PRIVATE FLANN_ONEAPI_STATIC)
target_compile_options(${SUBSYS_STATIC_NAME} PRIVATE -fsycl ${DPCPP_TARGET_OPTIONS}
                                                     ${FLANN_ONEDPL_COMPILE_OPTIONS})
target_link_options(${SUBSYS_STATIC_NAME} PUBLIC -fsycl ${DPCPP_TARGET_OPTIONS})
target_include_directories(
    ${SUBSYS_STATIC_NAME} PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../../>
                                 $<INSTALL_INTERFACE:include/flann-oneapi>)
target_link_libraries(${SUBSYS_STATIC_NAME} PUBLIC TBB::tbb oneDPL
                                                   $<INSTALL_INTERFACE:flann::flann_cpp>)

set_target_properties(${SUBSYS_STATIC_NAME} PROPERTIES OUTPUT_NAME flann_oneapi)

if(WIN32)
    set_target_properties(${SUBSYS_STATIC_NAME} PROPERTIES VS_PLATFORM_TOOLSET
                                                           "Intel(R) oneAPI DPC++ Compiler 2023")
endif()
install(
    TARGETS ${SUBSYS_STATIC_NAME}
    EXPORT ${oneapi_targets_export_name}
    RUNTIME DESTINATION bin COMPONENT oneapi_development
    LIBRARY DESTINATION ${FLANN_LIB_INSTALL_DIR} COMPONENT oneapi_development
    ARCHIVE DESTINATION ${FLANN_LIB_INSTALL_DIR} COMPONENT oneapi_development)
