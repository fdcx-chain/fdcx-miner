cmake_minimum_required(VERSION 3.16)

project(fdcxminer VERSION 0.19.0 LANGUAGES CXX C)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# Default to a Release build.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(APICORE "Build with API Server support" ON)
option(DEVBUILD "Log developer metrics" OFF)
option(LOWCPU "Low-CPU GPU pacing: sleep to the true (profiled) kernel time between launches (~6% CPU) instead of a back-to-back blocking read (~1 full core). Default OFF = max/steady hashrate." OFF)
option(MINER_LIBRARY "Build libfdcxminer, a shared library with a C interface for programs that mine themselves, instead of the fdcxminer program" OFF)

if(MINER_LIBRARY)
    # all static parts end up inside one shared library
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

if(APICORE)
    add_definitions(-DAPI_CORE)
endif()
if(DEVBUILD)
    add_definitions(-DDEV_BUILD)
endif()
if(LOWCPU)
    add_definitions(-DFDCX_LOWCPU_PACING)
endif()

# ---- dependencies: all from the system --------------------------------------
find_package(Boost CONFIG REQUIRED COMPONENTS system filesystem thread)

find_package(PkgConfig REQUIRED)
pkg_check_modules(JSONCPP REQUIRED jsoncpp)

# CLI11 is vendored as a single header (CLI/CLI.hpp); OpenCL comes from the system
# (found in libfdcxhash-cl). FDCXHash (the PoW) is built from the fdcx-hash submodule.

message("----------------------------------------------------------------------------")
message("-- CMake ${CMAKE_VERSION}")
message("-- Build ${CMAKE_BUILD_TYPE} / ${CMAKE_SYSTEM_NAME}")
message("----------------------------------------------------------------- components")
message("-- APICORE          Build API Server components                  ${APICORE}")
message("-- DEVBUILD         Build with dev logging                       ${DEVBUILD}")
message("-- MINER_LIBRARY    Shared library instead of program            ${MINER_LIBRARY}")
message("----------------------------------------------------------------------------")
message("")

include(CompilerSettings)
if(UNIX AND NOT APPLE)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libstdc++")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -static-libstdc++ -static-libgcc")
endif()

# Generate the build-info header (version + build environment).
configure_file(fdcxminer/buildinfo.h.in ${CMAKE_BINARY_DIR}/gen/fdcxminer/buildinfo.h @ONLY)
include_directories(${CMAKE_BINARY_DIR}/gen)

# jsoncpp headers available to all sources; libraries linked per target below.
include_directories(${JSONCPP_INCLUDE_DIRS})
link_directories(${JSONCPP_LIBRARY_DIRS})

if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/fdcx-hash/CMakeLists.txt)
    message(FATAL_ERROR "fdcx-hash submodule is missing: run git submodule update --init")
endif()
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/fdcx-hash ${CMAKE_CURRENT_BINARY_DIR}/fdcx-hash)

add_subdirectory(libdevcore)
add_subdirectory(libcore)
add_subdirectory(libhwmon)
add_subdirectory(libpoolprotocols)
add_subdirectory(libfdcxhash-cl)
if(APICORE)
    add_subdirectory(libapicore)
endif()
add_subdirectory(fdcxminer)

if(WIN32)
    set(CPACK_GENERATOR ZIP)
else()
    set(CPACK_GENERATOR TGZ)
endif()
set(CPACK_PACKAGE_FILE_NAME ${PROJECT_NAME})
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY FALSE)
include(CPack)
