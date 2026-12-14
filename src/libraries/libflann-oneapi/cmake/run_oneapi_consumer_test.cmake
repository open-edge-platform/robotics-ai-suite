foreach(variable SOURCE_DIR BINARY_DIR BUILD_DIR INSTALL_DIR CXX_COMPILER)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()

execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --prefix "${INSTALL_DIR}"
                        --component oneapi_runtime COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --prefix "${INSTALL_DIR}"
                        --component oneapi_development COMMAND_ERROR_IS_FATAL ANY)

execute_process(
    COMMAND
        "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${BINARY_DIR}"
        "-DCMAKE_PREFIX_PATH=${INSTALL_DIR}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
        COMMAND_ERROR_IS_FATAL ANY)

execute_process(COMMAND "${CMAKE_COMMAND}" --build "${BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)

foreach(executable flann-oneapi-consumer flann-oneapi-consumer-static)
    execute_process(COMMAND "${BINARY_DIR}/${executable}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
