cmake_minimum_required(VERSION 3.16)
project(fdcxhash_cl_test C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenCL REQUIRED)
find_package(CURL REQUIRED)

# Build our FDCXHash CPU lib (light cache + CPU hash = ground truth).
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../fdcx-hash ${CMAKE_CURRENT_BINARY_DIR}/fdcx-hash)

add_executable(fdcxhash-cl-test main.cpp)
target_include_directories(fdcxhash-cl-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../fdcx-hash)
target_link_libraries(fdcxhash-cl-test PRIVATE FDCXHash OpenCL::OpenCL)

add_executable(solo_miner solo_miner.cpp)
target_include_directories(solo_miner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../fdcx-hash)
target_link_libraries(solo_miner PRIVATE FDCXHash OpenCL::OpenCL CURL::libcurl)

# Kernel is loaded at runtime; copy it next to each binary.
foreach(t fdcxhash-cl-test solo_miner)
    add_custom_command(TARGET ${t} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/fdcxhash.cl
            $<TARGET_FILE_DIR:${t}>/fdcxhash.cl)
endforeach()
