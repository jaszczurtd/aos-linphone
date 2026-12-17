# GCC on AmigaOS 4: the C library and threads in every command, no
# position-independent code.
#
# AMIGAOS4_CLIB_FLAGS (from the toolchain file: newlib, native threads and
# pthreads) go into the compile and link rules themselves, so that projects
# which set their own CMAKE_C_FLAGS, as several third-party ports do, keep
# them, and configuration checks see the same C library. Executables are
# linked statically, so targets that ask for POSITION_INDEPENDENT_CODE get
# no extra flag.
set(CMAKE_C_COMPILE_OPTIONS_PIC "")
set(CMAKE_C_COMPILE_OPTIONS_PIE "")
set(CMAKE_C_COMPILE_OBJECT
    "<CMAKE_C_COMPILER> ${AMIGAOS4_CLIB_FLAGS} <DEFINES> <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")
set(CMAKE_C_LINK_EXECUTABLE
    "<CMAKE_C_COMPILER> ${AMIGAOS4_CLIB_FLAGS} <FLAGS> <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")
