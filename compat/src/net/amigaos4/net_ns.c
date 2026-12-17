/*
 * The Roadshow calls of libaosnet on AmigaOS 4, one thin function per call,
 * through the interface of the base that all threads share (net_base.c).
 * The error hook of that base sets errno in the calling thread. A call
 * after the base was closed at exit fails with ENETDOWN.
 */
#include "net_isocket.h"

#include <pthread.h>

/* Roadshow takes lengths as LONG; longer transfers become partial ones. */
#define AOS_NS_LONG_MAX 0x7fffffffUL

static LONG aos_ns_len(size_t len) {
    return len > AOS_NS_LONG_MAX ? (LONG)AOS_NS_LONG_MAX : (LONG)len;
}

#define AOS_NS_REQUIRE(failure)    \
    do {                           \
        if (aos_isocket == NULL) { \
            errno = ENETDOWN;      \
            return (failure);      \
        }                          \
    } while (0)

int aos_ns_available(void) {
    return aos_isocket != NULL;
}

int aos_ns_socket(int domain, int type, int protocol) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->socket(domain, type, protocol);
}

int aos_ns_close(int fd) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->CloseSocket(fd);
}

int aos_ns_bind(int fd, const struct sockaddr *addr, socklen_t len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->bind(fd, (struct sockaddr *)addr, len);
}

int aos_ns_connect(int fd, const struct sockaddr *addr, socklen_t len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->connect(fd, (struct sockaddr *)addr, len);
}

int aos_ns_listen(int fd, int backlog) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->listen(fd, backlog);
}

int aos_ns_accept(int fd, struct sockaddr *addr, socklen_t *len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->accept(fd, addr, len);
}

int aos_ns_shutdown(int fd, int how) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->shutdown(fd, how);
}

ssize_t aos_ns_send(int fd, const void *buf, size_t len, int flags) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->send(fd, (APTR)buf, aos_ns_len(len), flags);
}

ssize_t aos_ns_recv(int fd, void *buf, size_t len, int flags) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->recv(fd, buf, aos_ns_len(len), flags);
}

ssize_t aos_ns_sendto(int fd, const void *buf, size_t len, int flags, const struct sockaddr *to,
                      socklen_t tolen) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->sendto(fd, (APTR)buf, aos_ns_len(len), flags, (struct sockaddr *)to, tolen);
}

ssize_t aos_ns_recvfrom(int fd, void *buf, size_t len, int flags, struct sockaddr *from, socklen_t *fromlen) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->recvfrom(fd, buf, aos_ns_len(len), flags, from, fromlen);
}

ssize_t aos_ns_sendmsg(int fd, const struct msghdr *msg, int flags) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->sendmsg(fd, (struct msghdr *)msg, flags);
}

ssize_t aos_ns_recvmsg(int fd, struct msghdr *msg, int flags) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->recvmsg(fd, msg, flags);
}

int aos_ns_getsockopt(int fd, int level, int name, void *val, socklen_t *len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->getsockopt(fd, level, name, val, len);
}

int aos_ns_setsockopt(int fd, int level, int name, const void *val, socklen_t len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->setsockopt(fd, level, name, (APTR)val, len);
}

int aos_ns_getsockname(int fd, struct sockaddr *addr, socklen_t *len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->getsockname(fd, addr, len);
}

int aos_ns_getpeername(int fd, struct sockaddr *addr, socklen_t *len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->getpeername(fd, addr, len);
}

int aos_ns_ioctl(int fd, unsigned long request, void *arg) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->IoctlSocket(fd, request, arg);
}

int aos_ns_wait(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *timeout, unsigned long *mask) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->WaitSelect(nfds, r, w, e, timeout, mask);
}

int aos_ns_gethostname(char *name, size_t len) {
    AOS_NS_REQUIRE(-1);
    return aos_isocket->gethostname(name, aos_ns_len(len));
}

static pthread_mutex_t aos_ns_db_mutex = PTHREAD_MUTEX_INITIALIZER;

void aos_ns_db_lock(void) {
    pthread_mutex_lock(&aos_ns_db_mutex);
}

void aos_ns_db_unlock(void) {
    pthread_mutex_unlock(&aos_ns_db_mutex);
}

/* h_errno of the base after a failed host lookup. The database calls run
   under aos_ns_db_lock(), so no other lookup changes it in between. */
static int aos_ns_herrno(void) {
    struct TagItem tags[] = {
        {SBTM_GETVAL(SBTC_HERRNO), 0},
        {TAG_DONE, 0},
    };
    if (aos_isocket->SocketBaseTagList(tags) != 0) {
        return NO_RECOVERY;
    }
    return (int)tags[0].ti_Data;
}

struct hostent *aos_ns_gethostbyname(const char *name, int *herr) {
    if (aos_isocket == NULL) {
        *herr = NO_RECOVERY;
        errno = ENETDOWN;
        return NULL;
    }
    struct hostent *h = aos_isocket->gethostbyname((STRPTR)name);
    *herr = h == NULL ? aos_ns_herrno() : 0;
    return h;
}

struct hostent *aos_ns_gethostbyaddr(const void *addr, int len, int type, int *herr) {
    if (aos_isocket == NULL) {
        *herr = NO_RECOVERY;
        errno = ENETDOWN;
        return NULL;
    }
    struct hostent *h = aos_isocket->gethostbyaddr((STRPTR)addr, len, type);
    *herr = h == NULL ? aos_ns_herrno() : 0;
    return h;
}

struct servent *aos_ns_getservbyname(const char *name, const char *proto) {
    AOS_NS_REQUIRE(NULL);
    return aos_isocket->getservbyname((STRPTR)name, (STRPTR)proto);
}

struct servent *aos_ns_getservbyport(int port, const char *proto) {
    AOS_NS_REQUIRE(NULL);
    return aos_isocket->getservbyport(port, (STRPTR)proto);
}
