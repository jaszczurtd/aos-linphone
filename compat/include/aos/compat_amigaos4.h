/*
 * AmigaOS 4 part of aos_compat.h: newlib with the pthreads of the SDK and
 * Roadshow (included by aos_compat.h only).
 *
 * newlib declares the socket functions of newlib.library, which keeps
 * sockets in a descriptor table of its own. libaosnet replaces them with
 * calls on one Roadshow base shared by all threads, so this part hides the
 * newlib prototypes, and aos_compat.h declares the POSIX ones. The types
 * newlib lacks or defines differently from POSIX come from
 * aos/compat_amitcp.h, which MorphOS shares.
 */
#ifndef AOS_COMPAT_AMIGAOS4_H
#define AOS_COMPAT_AMIGAOS4_H

/* newlib declares the POSIX functions (strcasecmp(), strdup(), strtok_r(),
   fileno()...) only without __STRICT_ANSI__, which -std=c++17 defines, and
   knows no other feature macro for them. */
#undef __STRICT_ANSI__

/* Every unit must see the same value; newlib defaults to 256. */
#ifndef FD_SETSIZE
#define FD_SETSIZE 1024
#endif

/* The socket and database prototypes of <sys/socket.h> and <netdb.h>. */
#define NO_LIBC_NETWORK_FUNCTION_PROTOTYPES 1

#include <pthread.h>
#include <reent.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/uio.h>
/* struct msghdr of newlib has caddr_t members: renamed here and replaced
   by the one of aos/compat_amitcp.h. */
#define msghdr aos_newlib_msghdr
#include <sys/socket.h>
#undef msghdr
#include <netinet/in.h>
#include <netdb.h>
#include <time.h>
#include <unistd.h>

#ifndef SHUT_RD
#define SHUT_RD   0
#define SHUT_WR   1
#define SHUT_RDWR 2
#endif

/* Sockets never raise signals on AmigaOS, so the flag has nothing to do. */
#define MSG_NOSIGNAL 0

/* In the Roadshow <netinet/in.h>, which the newlib one hides. */
#ifndef INET_ADDRSTRLEN
#define INET_ADDRSTRLEN 16
#endif

#include "compat_amitcp.h"

/* getaddrinfo() flags and codes that the Roadshow <netdb.h> lacks, with
   the FreeBSD values. Its EAI_* codes are negative, as in glibc. */
#define AI_ALL        0x0100
#define AI_ADDRCONFIG 0x0400
#define AI_V4MAPPED   0x0800
#ifndef EAI_OVERFLOW
#define EAI_OVERFLOW -14
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Hidden with the other network prototypes; newlib declares the request
   as int. */
int ioctl(int fd, int request, ...);

/* From libaoscompat: nanosleep(), which newlib lacks. */
int nanosleep(const struct timespec *req, struct timespec *rem);

/* From libaoscompat: the POSIX timezone variable (seconds west of UTC),
   which newlib lacks, and the function that computes its value. */
extern long timezone;
long aos_timezone(void);

/* From libaosnet: pipe(), which newlib lacks (src/net/net_pipe.c). */
int pipe(int fds[2]);

#ifdef __cplusplus
}
#endif

#endif /* AOS_COMPAT_AMIGAOS4_H */
