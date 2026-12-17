/*
 * The order of the addresses of a host name (net_order.h).
 */
#include "net_order.h"

#include <string.h>
#include <sys/socket.h>

static int aos_net_is_on_link(const struct aos_gai_addr *a, const struct aos_net_v4net *nets, int n) {
    if (a->family != AF_INET) {
        return 0;
    }
    uint32_t v4;
    memcpy(&v4, a->addr, sizeof(v4));
    for (int i = 0; i < n; ++i) {
        if ((v4 & nets[i].mask) == (nets[i].addr & nets[i].mask)) {
            return 1;
        }
    }
    return 0;
}

void aos_net_order_on_link(struct aos_gai_addr *addrs, int count, const struct aos_net_v4net *nets, int n) {
    /* A stable partition: each on-link address moves down to the end of the
       on-link ones found so far; the few addresses of a name make the
       quadratic moves cheap. */
    int first_off_link = 0;
    for (int i = 0; i < count; ++i) {
        if (!aos_net_is_on_link(&addrs[i], nets, n)) {
            continue;
        }
        if (i != first_off_link) {
            struct aos_gai_addr on_link = addrs[i];
            memmove(&addrs[first_off_link + 1], &addrs[first_off_link],
                    (size_t)(i - first_off_link) * sizeof(*addrs));
            addrs[first_off_link] = on_link;
        }
        ++first_off_link;
    }
}
