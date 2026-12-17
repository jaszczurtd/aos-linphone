/*
 * Private header of libaosnet for AmigaOS 4: the Roadshow interface that
 * net_base.c opens before main() and net_ns.c calls.
 */
#ifndef AOS_NET_AMIGAOS4_ISOCKET_H
#define AOS_NET_AMIGAOS4_ISOCKET_H

#include "../mapped/net_internal.h"

#include <interfaces/bsdsocket.h>

/* The interface of the base all threads share; NULL while
   bsdsocket.library is not open. */
extern struct SocketIFace *aos_isocket;

#endif /* AOS_NET_AMIGAOS4_ISOCKET_H */
