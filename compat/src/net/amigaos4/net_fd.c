/*
 * Socket numbers of libaosnet on AmigaOS 4.
 *
 * All threads share one Roadshow base and so one descriptor table, whose
 * descriptors start at 0 like the file descriptors of newlib. Socket number
 * AOS_SOCK_BASE + d stands for Roadshow descriptor d; the table below says
 * which numbers are open and remembers O_NONBLOCK for F_GETFL.
 *
 * close() shuts the socket down before closing it, as on MorphOS, so that
 * a WaitSelect() of another thread on it returns.
 */
#include "net_isocket.h"

#include <pthread.h>
#include <sys/ioctl.h>

struct aos_sock {
    int open;
    int nonblock;
};

static struct aos_sock aos_socks[AOS_SOCK_MAX];
static pthread_mutex_t aos_socks_lock = PTHREAD_MUTEX_INITIALIZER;

int aos_sock_get(int fd) {
    if (!aos_sock_in_range(fd)) {
        errno = EBADF;
        return -1;
    }
    int nsfd = fd - AOS_SOCK_BASE;
    pthread_mutex_lock(&aos_socks_lock);
    int open = aos_socks[nsfd].open;
    pthread_mutex_unlock(&aos_socks_lock);
    if (!open) {
        errno = EBADF;
        return -1;
    }
    return nsfd;
}

int aos_sock_add(int nsfd, int domain, int type, int protocol) {
    (void)domain;
    (void)type;
    (void)protocol;
    if (nsfd >= AOS_SOCK_MAX) {
        /* The table was not enlarged (net_base.c). */
        aos_ns_close(nsfd);
        errno = EMFILE;
        return -1;
    }
    pthread_mutex_lock(&aos_socks_lock);
    aos_socks[nsfd].open = 1;
    aos_socks[nsfd].nonblock = 0;
    pthread_mutex_unlock(&aos_socks_lock);
    return AOS_SOCK_BASE + nsfd;
}

int aos_sock_close(int fd) {
    if (!aos_sock_in_range(fd)) {
        errno = EBADF;
        return -1;
    }
    int nsfd = fd - AOS_SOCK_BASE;
    /* Held until the descriptor is closed: Roadshow can hand it out again
       right after, and aos_sock_add() must not see the old entry. */
    pthread_mutex_lock(&aos_socks_lock);
    if (!aos_socks[nsfd].open) {
        pthread_mutex_unlock(&aos_socks_lock);
        errno = EBADF;
        return -1;
    }
    aos_socks[nsfd].open = 0;
    int saved = errno;
    aos_ns_shutdown(nsfd, SHUT_RDWR);
    errno = saved;
    int rc = aos_ns_close(nsfd);
    pthread_mutex_unlock(&aos_socks_lock);
    return rc;
}

int aos_sock_set_nonblock(int fd, int on) {
    int nsfd = aos_sock_get(fd);
    if (nsfd < 0) {
        return -1;
    }
    long value = on ? 1 : 0;
    if (aos_ns_ioctl(nsfd, FIONBIO, &value) != 0) {
        return -1;
    }
    pthread_mutex_lock(&aos_socks_lock);
    aos_socks[nsfd].nonblock = on ? 1 : 0;
    pthread_mutex_unlock(&aos_socks_lock);
    return 0;
}

int aos_sock_nonblock(int fd) {
    if (!aos_sock_in_range(fd)) {
        return 0;
    }
    pthread_mutex_lock(&aos_socks_lock);
    int on = aos_socks[fd - AOS_SOCK_BASE].nonblock;
    pthread_mutex_unlock(&aos_socks_lock);
    return on;
}
