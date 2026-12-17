/*
 * bsdsocket.library for the whole program, on AmigaOS 4.
 *
 * The library is opened once, in the program's main task, by a constructor
 * that runs before main() and before C++ static constructors, and its base
 * is shared with every thread (SBTC_CAN_SHARE_LIBRARY_BASES), as on AROS:
 * without sharing, Roadshow accepts a base only from the task that opened
 * it. Errors reach errno through SBTC_ERROR_HOOK, which the stack calls in
 * the context of the thread whose call failed, so each thread sees its own
 * errno. The descriptor table is enlarged to the AOS_SOCK_MAX socket
 * numbers of libaosnet.
 */
#include "net_isocket.h"

#include "../net_dnslist.h"

#include <libraries/bsdsocket.h>
#include <proto/exec.h>
#include <utility/hooks.h>

#define AOS_NET_BSDSOCKET_VERSION 4

struct SocketIFace *aos_isocket = NULL;
static struct Library *aos_net_base = NULL;
/* errno value describing why the library is not open; 0 while it is. */
static int aos_net_open_error = ENETDOWN;

static uint32 aos_net_error_hook(struct Hook *hook, APTR object, struct ErrorHookMsg *msg) {
    (void)hook;
    (void)object;
    /* The message may grow in later releases; h_errno stays in the base
       (SBTC_HERRNO, net_ns.c). */
    if (msg->ehm_Size >= sizeof(*msg) && msg->ehm_Action == EHMA_Set_errno) {
        errno = (int)msg->ehm_Code;
    }
    return 0;
}

static struct Hook aos_net_hook = {{NULL, NULL}, (HOOKFUNC)aos_net_error_hook, NULL, NULL};

__attribute__((constructor(101))) static void aos_net_open(void) {
    struct Library *base = IExec->OpenLibrary("bsdsocket.library", AOS_NET_BSDSOCKET_VERSION);
    if (base == NULL) {
        /* Roadshow is not running. The program still starts; every network
           call fails with ENETDOWN. */
        aos_net_open_error = ENETDOWN;
        return;
    }
    struct SocketIFace *iface = (struct SocketIFace *)IExec->GetInterface(base, "main", 1, NULL);
    struct TagItem tags[] = {
        {SBTM_SETVAL(SBTC_ERROR_HOOK), (uint32)&aos_net_hook},
        {SBTM_SETVAL(SBTC_CAN_SHARE_LIBRARY_BASES), TRUE},
        {TAG_DONE, 0},
    };
    if (iface == NULL || iface->SocketBaseTagList(tags) != 0) {
        if (iface != NULL) {
            IExec->DropInterface((struct Interface *)iface);
        }
        IExec->CloseLibrary(base);
        aos_net_open_error = ENOSYS;
        return;
    }
    /* A smaller table only limits the number of open sockets. */
    struct TagItem size[] = {
        {SBTM_SETVAL(SBTC_DTABLESIZE), AOS_SOCK_MAX},
        {TAG_DONE, 0},
    };
    iface->SocketBaseTagList(size);

    aos_net_base = base;
    aos_isocket = iface;
    aos_net_open_error = 0;
}

__attribute__((destructor(101))) static void aos_net_close(void) {
    if (aos_isocket != NULL) {
        struct SocketIFace *iface = aos_isocket;
        aos_isocket = NULL;
        aos_net_open_error = ENETDOWN;
        IExec->DropInterface((struct Interface *)iface);
        IExec->CloseLibrary(aos_net_base);
        aos_net_base = NULL;
    }
}

int aos_net_status(void) {
    return aos_net_open_error;
}

int aos_net_dns_servers(char (*out)[AOS_NET_ADDRSTRLEN], int max) {
    if (aos_isocket == NULL) {
        errno = aos_net_open_error;
        return -1;
    }
    if (max < 0 || (max > 0 && out == NULL)) {
        errno = EINVAL;
        return -1;
    }

    struct List *list = aos_isocket->ObtainDomainNameServerList();
    if (list == NULL) {
        errno = ENOMEM;
        return -1;
    }
    int count = aos_net_dns_copy(list, out, max);
    aos_isocket->ReleaseDomainNameServerList(list);
    return count;
}
