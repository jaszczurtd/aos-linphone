/*
 * The order of the addresses of a host name: those on a network of this
 * computer come first (compat/src/net/net_order.h). On MorphOS also the
 * networks of the interfaces, which getaddrinfo() orders by.
 */
#include "aos_test.h"

#include "aos/net.h"
#include "net_order.h"

#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

static struct aos_gai_addr addr_of(const char *text) {
    struct aos_gai_addr a;
    memset(&a, 0, sizeof(a));
    a.family = strchr(text, ':') != NULL ? AF_INET6 : AF_INET;
    inet_pton(a.family, text, a.addr);
    return a;
}

static struct aos_net_v4net net_of(const char *addr, const char *mask) {
    struct aos_net_v4net net;
    inet_pton(AF_INET, addr, &net.addr);
    inet_pton(AF_INET, mask, &net.mask);
    return net;
}

/* 1 when addrs holds the addresses of expected, in that order. */
static int same_order(const struct aos_gai_addr *addrs, const char *const *expected, int count) {
    for (int i = 0; i < count; ++i) {
        struct aos_gai_addr want = addr_of(expected[i]);
        if (addrs[i].family != want.family || memcmp(addrs[i].addr, want.addr, sizeof(want.addr)) != 0) {
            return 0;
        }
    }
    return 1;
}

static void check_order(void) {
    /* As a resolver may answer for a computer with several interfaces:
       another LAN, the local one, IPv6, a VPN, the local one again. */
    static const char *const answer[] = {"192.168.2.180", "192.168.122.1", "fe80::1", "10.8.0.4", "192.168.122.7"};
    static const char *const on_link_first[] = {"192.168.122.1", "192.168.122.7", "192.168.2.180", "fe80::1",
                                                "10.8.0.4"};
    enum { COUNT = sizeof(answer) / sizeof(answer[0]) };
    struct aos_gai_addr addrs[COUNT];
    struct aos_net_v4net nets[2] = {net_of("127.0.0.1", "255.0.0.0"), net_of("192.168.122.254", "255.255.255.0")};

    for (int i = 0; i < COUNT; ++i) {
        addrs[i] = addr_of(answer[i]);
    }
    aos_net_order_on_link(addrs, COUNT, nets, 2);
    AOS_CHECK(same_order(addrs, on_link_first, COUNT),
              "the addresses on a local network come first, both groups in their order");

    for (int i = 0; i < COUNT; ++i) {
        addrs[i] = addr_of(answer[i]);
    }
    aos_net_order_on_link(addrs, COUNT, NULL, 0);
    AOS_CHECK(same_order(addrs, answer, COUNT), "without local networks the order stays");

    struct aos_net_v4net other = net_of("172.16.0.1", "255.255.0.0");
    aos_net_order_on_link(addrs, COUNT, &other, 1);
    AOS_CHECK(same_order(addrs, answer, COUNT), "with no address on a local network the order stays");

    static const char *const link_local[] = {"169.254.20.3", "169.254.7.9"};
    struct aos_gai_addr two[2] = {addr_of(link_local[0]), addr_of(link_local[1])};
    struct aos_net_v4net zeroconf = net_of("169.254.77.7", "255.255.0.0");
    aos_net_order_on_link(two, 2, &zeroconf, 1);
    AOS_CHECK(same_order(two, link_local, 2), "addresses all on the local network keep their order");
}

#if defined(__MORPHOS__) || defined(__amigaos4__)
static void check_local_networks(void) {
    struct aos_net_v4net nets[32];
    int n = aos_net_local_v4nets(nets, 32);
    int loopback = 0;
    struct in_addr lo;
    inet_pton(AF_INET, "127.0.0.1", &lo);
    for (int i = 0; i < n; ++i) {
        printf("info: local network %08lx/%08lx\n", (unsigned long)ntohl(nets[i].addr),
               (unsigned long)ntohl(nets[i].mask));
        if ((lo.s_addr & nets[i].mask) == (nets[i].addr & nets[i].mask) && nets[i].mask != 0) {
            loopback = 1;
        }
    }
    AOS_CHECK(n >= 1, "aos_net_local_v4nets() lists the interfaces that are up");
    AOS_CHECK(loopback, "aos_net_local_v4nets() lists the loopback network");
    AOS_CHECK(aos_net_local_v4nets(nets, 0) == 0, "aos_net_local_v4nets() copies nothing into no room");
}
#endif

int main(void) {
    check_order();
#if defined(__MORPHOS__) || defined(__amigaos4__)
    AOS_CHECK(aos_net_status() == 0, "bsdsocket.library opened before main()");
    if (aos_net_status() == 0) {
        check_local_networks();
    }
#endif
    return aos_test_result();
}
