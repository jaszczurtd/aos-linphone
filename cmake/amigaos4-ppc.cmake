# CMake toolchain file for AmigaOS 4 (PowerPC).
#
# Uses the ppc-amigaos cross GCC of scripts/build-amigaos4-toolchain.sh,
# whose directory holds bin/ppc-amigaos-gcc and the AmigaOS 4 SDK in
# ppc-amigaos/SDK:
#
#   cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/amigaos4-ppc.cmake \
#         -DAMIGAOS4_TOOLCHAIN_DIR=<directory with bin/ppc-amigaos-gcc>
#
# AMIGAOS4_TOOLCHAIN_DIR can also come from the environment. Programs use
# the newlib C library and the pthreads of the SDK; C++ threads need the
# native thread model of libstdc++ (-athread=native).
# Platform/AmigaOS4-GNU-*.cmake put these flags into every compile and link
# command.

set(CMAKE_SYSTEM_NAME AmigaOS4)
set(CMAKE_SYSTEM_PROCESSOR ppc)

# Platform/AmigaOS4.cmake lives next to this file.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")

if(NOT AMIGAOS4_TOOLCHAIN_DIR)
    set(AMIGAOS4_TOOLCHAIN_DIR "$ENV{AMIGAOS4_TOOLCHAIN_DIR}")
endif()
if(NOT AMIGAOS4_TOOLCHAIN_DIR OR NOT EXISTS "${AMIGAOS4_TOOLCHAIN_DIR}/bin/ppc-amigaos-gcc")
    message(FATAL_ERROR
        "AMIGAOS4_TOOLCHAIN_DIR must name the directory that contains bin/ppc-amigaos-gcc")
endif()
# try_compile() projects read the toolchain file again.
set(ENV{AMIGAOS4_TOOLCHAIN_DIR} "${AMIGAOS4_TOOLCHAIN_DIR}")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
    AMIGAOS4_TOOLCHAIN_DIR CMAKE_C_STANDARD_LIBRARIES CMAKE_CXX_STANDARD_LIBRARIES)

set(_amigaos4_prefix "${AMIGAOS4_TOOLCHAIN_DIR}/bin/ppc-amigaos-")
set(CMAKE_C_COMPILER "${_amigaos4_prefix}gcc")
set(CMAKE_CXX_COMPILER "${_amigaos4_prefix}g++")
set(CMAKE_AR "${_amigaos4_prefix}ar" CACHE FILEPATH "AmigaOS 4 archiver")
set(CMAKE_RANLIB "${_amigaos4_prefix}ranlib" CACHE FILEPATH "AmigaOS 4 ranlib")
set(CMAKE_NM "${_amigaos4_prefix}nm" CACHE FILEPATH "AmigaOS 4 nm")
set(CMAKE_OBJDUMP "${_amigaos4_prefix}objdump" CACHE FILEPATH "AmigaOS 4 objdump")
set(CMAKE_STRIP "${_amigaos4_prefix}strip" CACHE FILEPATH "AmigaOS 4 strip")

# The C library and threads of every compile and link command.
set(AMIGAOS4_CLIB_FLAGS "-mcrt=newlib -athread=native -pthread")

# GCC finds the SDK itself, under a path compiled into it, so there is no
# sysroot. The newlib part of the SDK and its local/ libraries (pthreads)
# are the find roots, after the prefixes holding AmigaOS 4 libraries built
# outside the SDK (CMAKE_PREFIX_PATH).
set(_amigaos4_sdk "${AMIGAOS4_TOOLCHAIN_DIR}/ppc-amigaos/SDK")
set(CMAKE_FIND_ROOT_PATH ${CMAKE_PREFIX_PATH} "${_amigaos4_sdk}/local/newlib" "${_amigaos4_sdk}/newlib")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
