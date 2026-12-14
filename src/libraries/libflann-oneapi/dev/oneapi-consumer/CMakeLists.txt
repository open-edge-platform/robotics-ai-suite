cmake_minimum_required(VERSION 3.20)

project(flann_oneapi_consumer LANGUAGES CXX)

find_package(flann-oneapi 1.9.2 EXACT CONFIG REQUIRED)

add_executable(flann-oneapi-consumer main.cpp)
target_link_libraries(flann-oneapi-consumer PRIVATE flann_oneapi::flann_oneapi)

add_executable(flann-oneapi-consumer-static main.cpp)
target_link_libraries(flann-oneapi-consumer-static PRIVATE flann_oneapi::flann_oneapi_static)
