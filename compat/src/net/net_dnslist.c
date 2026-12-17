/*
 * The DNS server list of the Roadshow API (net_dnslist.h).
 */
#include "net_dnslist.h"

#include <libraries/bsdsocket.h>
#include <string.h>

int aos_net_dns_copy(const struct List *list, char (*out)[AOS_NET_ADDRSTRLEN], int max) {
    int count = 0;
    for (const struct Node *n = list->lh_Head; n->ln_Succ != NULL; n = n->ln_Succ) {
        const struct DomainNameServerNode *dns = (const struct DomainNameServerNode *)n;
        if (dns->dnsn_Address == NULL || dns->dnsn_Address[0] == '\0') {
            continue;
        }
        if (count < max) {
            strncpy(out[count], (const char *)dns->dnsn_Address, AOS_NET_ADDRSTRLEN - 1);
            out[count][AOS_NET_ADDRSTRLEN - 1] = '\0';
        }
        ++count;
    }
    return count;
}
