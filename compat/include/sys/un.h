/*
 * sys/un.h - the address of a local socket, for AmigaOS 4, whose newlib has
 * no such header. Roadshow has no local sockets: socket(AF_UNIX) fails, and
 * the type only lets code that knows them compile (the pipes of bctoolbox).
 * The other systems have a header of their own.
 */
#ifndef __amigaos4__
#include_next <sys/un.h>
#else

#ifndef AOS_SYS_UN_H
#define AOS_SYS_UN_H

#include <sys/socket.h>

struct sockaddr_un {
    unsigned char sun_len;
    unsigned char sun_family;
    char sun_path[104];
};

#endif /* AOS_SYS_UN_H */

#endif /* __amigaos4__ */
