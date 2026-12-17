/*
 * Private header of libaosnet: the DNS server list of the Roadshow API
 * (ObtainDomainNameServerList()), which AROSTCP and Roadshow on AmigaOS 4
 * have.
 */
#ifndef AOS_NET_DNSLIST_H
#define AOS_NET_DNSLIST_H

#include "aos/net.h"

#include <exec/lists.h>

/**
 * @brief Copies the server addresses of a list from
 *        ObtainDomainNameServerList(), as aos_net_dns_servers() returns
 *        them.
 *
 * @param list  The list; the caller releases it.
 * @param out   Receives up to @p max addresses; may be NULL when @p max is 0.
 * @param max   Capacity of @p out, at least 0.
 * @return Number of servers in the list, which may exceed @p max.
 */
int aos_net_dns_copy(const struct List *list, char (*out)[AOS_NET_ADDRSTRLEN], int max);

#endif /* AOS_NET_DNSLIST_H */
