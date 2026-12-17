/*
 * Private header of libaosnet: the order of the addresses getaddrinfo()
 * returns for a host name.
 *
 * glibc puts the addresses on a network of this computer first (RFC 6724,
 * rule 9). belle-sip relies on that or on connect(): it tries the addresses
 * of a name in turn and moves on when connect() reports that a UDP address
 * has no route. NetStack (MorphOS) accepts such a connect() and fails only
 * when sending, so an unreachable address that comes first, as off-link
 * addresses do without a default route, would stop it there.
 */
#ifndef AOS_NET_ORDER_H
#define AOS_NET_ORDER_H

#include <stdint.h>

/** One address of a getaddrinfo() result: AF_INET (4 bytes) or AF_INET6. */
struct aos_gai_addr {
    int family;
    unsigned char addr[16];
};

/** An IPv4 network of this computer: address and mask in network order. */
struct aos_net_v4net {
    uint32_t addr;
    uint32_t mask;
};

/**
 * @brief Moves the IPv4 addresses that lie on one of @p nets before the
 *        others, keeping the order within both groups.
 *
 * @param addrs   Addresses to reorder in place.
 * @param count   Number of entries in @p addrs.
 * @param nets    Networks of this computer; may be NULL when @p n is 0.
 * @param n       Number of entries in @p nets.
 */
void aos_net_order_on_link(struct aos_gai_addr *addrs, int count, const struct aos_net_v4net *nets, int n);

#if defined(__MORPHOS__) || defined(__amigaos4__)
/**
 * @brief Copies the IPv4 networks of the interfaces that are up, the
 *        loopback included.
 *
 * @param nets  Array receiving up to @p max networks.
 * @param max   Capacity of @p nets.
 * @return Number of networks copied, or -1 with errno set when NetStack
 *         cannot list the interfaces.
 */
int aos_net_local_v4nets(struct aos_net_v4net *nets, int max);
#endif

#endif /* AOS_NET_ORDER_H */
