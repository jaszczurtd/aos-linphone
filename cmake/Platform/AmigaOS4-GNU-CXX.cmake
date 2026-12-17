# GCC on AmigaOS 4: the C library and threads in every command, no
# position-independent code (see AmigaOS4-GNU-C.cmake).
#
# GCC for AmigaOS 4 defaults to -fno-use-cxa-atexit, and then registers no
# destructors of thread_local objects at all. -fuse-cxa-atexit registers
# them through libstdc++; destructors of static objects then go through
# __cxa_atexit() of newlib, whose calls name __dso_handle, which the startup
# code of a static program does not define. libaoscompat defines it
# (compat/src/misc/amigaos4/cxa.c), so every C++ program needs libaoscompat.
set(CMAKE_CXX_COMPILE_OPTIONS_PIC "")
set(CMAKE_CXX_COMPILE_OPTIONS_PIE "")
set(CMAKE_CXX_COMPILE_OBJECT
    "<CMAKE_CXX_COMPILER> ${AMIGAOS4_CLIB_FLAGS} -fuse-cxa-atexit <DEFINES> <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")
set(CMAKE_CXX_LINK_EXECUTABLE
    "<CMAKE_CXX_COMPILER> ${AMIGAOS4_CLIB_FLAGS} <FLAGS> <CMAKE_CXX_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")
