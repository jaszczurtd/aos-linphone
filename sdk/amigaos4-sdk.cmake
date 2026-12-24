# Initial cache for building linphone-sdk for AmigaOS 4 (cmake -C).
#
# Requires AOS_PREFIX: the prefix holding the installed compatibility layer
# (libaosnet, libaoscompat, aos_compat.h) and the dependency ports from
# deps/. The SDK is installed into the same prefix.
#
#   cmake -S third_party/linphone-sdk -B build-sdk -G Ninja \
#         -DAOS_PREFIX=<prefix> -C sdk/amigaos4-sdk.cmake \
#         -DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/amigaos4-ppc.cmake \
#         -DAMIGAOS4_TOOLCHAIN_DIR=<toolchain>
#
# The settings themselves are in sdk-common.cmake. On top of them:
#
#  - every link wraps close(), read(), write(), fcntl() and ioctl() of
#    newlib, so that they reach the socket numbers of libaosnet, and takes
#    __dso_handle from libaoscompat (cmake/Platform/AmigaOS4-GNU-CXX.cmake);
#  - no zlib: the SDK uses it only when found, and the AmigaOS 4 SDK has
#    none;
#  - libm is linked as -lm.

if(NOT AOS_PREFIX)
    message(FATAL_ERROR "pass -DAOS_PREFIX=<prefix> before -C amigaos4-sdk.cmake")
endif()

set(_aos_libs "-L${AOS_PREFIX}/lib -laosnet -laoscompat -lpthread")
string(APPEND _aos_libs " -Wl,--wrap=close,--wrap=read,--wrap=write,--wrap=fcntl,--wrap=ioctl,-u,__wrap_close,-u,__dso_handle")
set(CMAKE_C_STANDARD_LIBRARIES "${_aos_libs}" CACHE STRING "")
set(CMAKE_CXX_STANDARD_LIBRARIES "${_aos_libs}" CACHE STRING "")
set(CMAKE_DISABLE_FIND_PACKAGE_ZLIB ON CACHE BOOL "")
# As in morphos-sdk.cmake: FindOpus of mediastreamer2 does not find libm in
# the library directories of the compiler driver.
set(_m_LIBRARY "m" CACHE STRING "")

include("${CMAKE_CURRENT_LIST_DIR}/sdk-common.cmake")
