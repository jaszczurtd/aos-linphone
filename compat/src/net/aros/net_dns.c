/*
 * DNS servers configured in AROSTCP. The linphone resolver looks for them
 * in /etc/resolv.conf, which AROS does not have; the application passes
 * this list to linphone_core_set_dns_servers() instead.
 */
#include "net_internal.h"

#include "../net_dnslist.h"

int aos_net_dns_servers(char (*out)[AOS_NET_ADDRSTRLEN], int max) {
    AOS_NET_REQUIRE_BASE(-1);
    if (max < 0 || (max > 0 && out == NULL)) {
        errno = EINVAL;
        return -1;
    }

    struct List *list = __ObtainDomainNameServerList_WB(SocketBase);
    if (list == NULL) {
        errno = ENOMEM;
        return -1;
    }

    int count = aos_net_dns_copy(list, out, max);
    __ReleaseDomainNameServerList_WB(SocketBase, list);
    return count;
}
