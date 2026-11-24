# Cross build of fdcxminer for macOS on Apple Silicon (arm64) with clang and lld,
# from Windows or Linux, against a macOS SDK.
#
#   cmake -S . -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-macos-arm64.cmake
#         -DMACOS_SDK=<macOS SDK folder>
#         [-DMACOS_LIB_STUBS=<folder with libSystem.tbd, libc++.tbd, libc++abi.tbd>]
#         -DCMAKE_PREFIX_PATH="<Boost for macOS>;<jsoncpp for macOS>"
#         -DOpenCL_INCLUDE_DIR=<folder with CL/cl.h>
#         -DOpenCL_LIBRARY=<repo>/libfdcxhash-cl/CL/OpenCL.tbd
#
# MACOS_SDK and MACOS_LIB_STUBS can also come from the environment. The SDK of Xcode
# links as it is. An SDK copied from a Mac's own libraries holds libSystem only as
# arm64e and libc++ without export tables; text stubs (.tbd) of those three libraries
# with arm64 in MACOS_LIB_STUBS are then found before them.
# Boost (system, filesystem, thread) and jsoncpp must be built for arm64 macOS.
# OpenCL_INCLUDE_DIR holds only the Khronos headers, never a whole Windows include folder.
# OpenCL.tbd only links the miner, the Mac loads its own OpenCL framework at run time.

set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_SYSTEM_PROCESSOR arm64)
set(CMAKE_OSX_ARCHITECTURES arm64)
set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0) # same as fdcx-hash

if(NOT MACOS_SDK AND DEFINED ENV{MACOS_SDK})
  set(MACOS_SDK "$ENV{MACOS_SDK}")
endif()

if(NOT MACOS_SDK)
  message(FATAL_ERROR "Set MACOS_SDK to the folder of a macOS SDK")
endif()

if(NOT MACOS_LIB_STUBS AND DEFINED ENV{MACOS_LIB_STUBS})
  set(MACOS_LIB_STUBS "$ENV{MACOS_LIB_STUBS}")
endif()

# compiler checks run this file again, they need the same folders
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MACOS_SDK MACOS_LIB_STUBS)

set(CMAKE_OSX_SYSROOT "${MACOS_SDK}")
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET arm64-apple-macos12.0)
set(CMAKE_CXX_COMPILER_TARGET arm64-apple-macos12.0)
set(CMAKE_ASM_COMPILER clang)
set(CMAKE_ASM_COMPILER_TARGET arm64-apple-macos12.0)

# C++ headers of the SDK, clang of another system would take its own ones first
set(CMAKE_CXX_FLAGS_INIT "-nostdinc++ -isystem \"${MACOS_SDK}/usr/include/c++/v1\"")

# OpenCL headers for every part of the miner, like the framework headers on a Mac
if(OpenCL_INCLUDE_DIR)
  string(APPEND CMAKE_C_FLAGS_INIT " -isystem \"${OpenCL_INCLUDE_DIR}\"")
  string(APPEND CMAKE_CXX_FLAGS_INIT " -isystem \"${OpenCL_INCLUDE_DIR}\"")
endif()

set(MACOS_LINK_FLAGS "-fuse-ld=lld")

if(MACOS_LIB_STUBS)
  string(APPEND MACOS_LINK_FLAGS " -L\"${MACOS_LIB_STUBS}\"")
endif()

set(CMAKE_EXE_LINKER_FLAGS_INIT "${MACOS_LINK_FLAGS}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${MACOS_LINK_FLAGS}")

# programs of the build machine, libraries of the SDK and of the given prefixes
set(CMAKE_FIND_ROOT_PATH "${MACOS_SDK}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
