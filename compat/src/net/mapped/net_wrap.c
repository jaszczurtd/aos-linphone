/*
 * close(), read(), write(), fcntl() and ioctl() on socket numbers.
 *
 * These functions of the C library (libnix, newlib) work on its file
 * descriptors only, and libaosnet cannot replace them by plain
 * definitions: in libnix close() and fcntl() share an object file with
 * open(). Programs are linked with --wrap for these names (the aosnet
 * target in compat/CMakeLists.txt, sdk/<system>-sdk.cmake): the __wrap_
 * functions below handle socket numbers and pass any other descriptor to
 * the C library through __real_. libnix has no ioctl(), so on MorphOS it
 * is defined here for sockets only; newlib has one, which is wrapped too.
 */
#include "net_internal.h"

#include <fcntl.h>
#include <stdarg.h>
#include <sys/ioctl.h>

int __real_close(int fd);
ssize_t __real_read(int fd, void *buf, size_t len);
ssize_t __real_write(int fd, const void *buf, size_t len);
int __real_fcntl(int fd, int cmd, ...);

int __wrap_close(int fd);
ssize_t __wrap_read(int fd, void *buf, size_t len);
ssize_t __wrap_write(int fd, const void *buf, size_t len);
int __wrap_fcntl(int fd, int cmd, ...);

int __wrap_close(int fd) {
    return aos_sock_in_range(fd) ? aos_sock_close(fd) : __real_close(fd);
}

ssize_t __wrap_read(int fd, void *buf, size_t len) {
    return aos_sock_in_range(fd) ? recv(fd, buf, len, 0) : __real_read(fd, buf, len);
}

ssize_t __wrap_write(int fd, const void *buf, size_t len) {
    return aos_sock_in_range(fd) ? send(fd, buf, len, 0) : __real_write(fd, buf, len);
}

int __wrap_fcntl(int fd, int cmd, ...) {
    va_list ap;
    va_start(ap, cmd);
    long arg = va_arg(ap, long);
    va_end(ap);

    if (!aos_sock_in_range(fd)) {
        return __real_fcntl(fd, cmd, arg);
    }
    if (aos_sock_get(fd) < 0) {
        return -1;
    }
    switch (cmd) {
    case F_GETFL:
        return O_RDWR | (aos_sock_nonblock(fd) ? O_NONBLOCK : 0);
    case F_SETFL:
        return aos_sock_set_nonblock(fd, (arg & O_NONBLOCK) != 0);
    case F_GETFD:
    case F_SETFD:
        /* No exec() on these systems: close-on-exec has no meaning. */
        return 0;
    default:
        errno = EINVAL;
        return -1;
    }
}

/* ioctl() on socket number fd. */
static int aos_sock_ioctl(int fd, unsigned long request, void *arg) {
    int nsfd = aos_sock_get(fd);
    if (nsfd < 0) {
        return -1;
    }
    if (request == FIONBIO) {
        return aos_sock_set_nonblock(fd, arg != NULL && *(const int *)arg != 0);
    }
    return aos_ns_ioctl(nsfd, request, arg);
}

#ifdef __amigaos4__
/* newlib declares the request as int. */
int __real_ioctl(int fd, int request, ...);
int __wrap_ioctl(int fd, int request, ...);

int __wrap_ioctl(int fd, int request, ...) {
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);

    if (!aos_sock_in_range(fd)) {
        return __real_ioctl(fd, request, arg);
    }
    return aos_sock_ioctl(fd, (unsigned int)request, arg);
}
#else
int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);

    if (!aos_sock_in_range(fd)) {
        /* Not a socket: libnix has no ioctl() for its files. */
        errno = ENOTTY;
        return -1;
    }
    return aos_sock_ioctl(fd, request, arg);
}
#endif
