cmake_minimum_required(VERSION 3.22)
project(dlio_gcc_abi_consumer LANGUAGES CXX)

find_package(dlio CONFIG REQUIRED)

add_executable(dlio_gcc_abi_consumer main.cpp)
target_link_libraries(dlio_gcc_abi_consumer PRIVATE dlio::dlio)
