/*
 * __dso_handle for C++ objects built with -fuse-cxa-atexit
 * (cmake/Platform/AmigaOS4-GNU-CXX.cmake). Their calls of __cxa_atexit(),
 * which newlib provides, name it; the startup code of a shared object
 * defines it, that of a static program does not. A program is not a
 * shared object, so the handle is NULL, as in the crtbegin.o of glibc.
 */
void *__dso_handle = 0;
