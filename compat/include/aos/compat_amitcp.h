/*
 * POSIX socket types over the AmiTCP-era headers of libnix (MorphOS) and
 * newlib (AmigaOS 4), whose stacks have IPv4 only. The system part of
 * aos_compat.h includes it after <sys/socket.h> and <netinet/in.h>.
 *
 * struct msghdr of these headers has caddr_t (char *) members where POSIX
 * has void *, and code that assigns a struct sockaddr * to them does not
 * compile. The system part renames that structure while it includes
 * <sys/socket.h>; this header defines one with the same layout. The IPv6
 * types let code that uses them compile; libaosnet rejects AF_INET6
 * sockets.
 */
#ifndef AOS_COMPAT_AMITCP_H
#define AOS_COMPAT_AMITCP_H

struct msghdr {
    void *msg_name;
    socklen_t msg_namelen;
    struct iovec *msg_iov;
    unsigned int msg_iovlen;
    void *msg_control;
    socklen_t msg_controllen;
    int msg_flags;
};

/* Control messages: CMSG_NXTHDR() of libnix uses ALIGN() without defining
   it, both do arithmetic on msg_control, and CMSG_SPACE() and CMSG_LEN()
   are missing. */
#ifndef ALIGN
#define ALIGN(p) (((unsigned long)(p) + 3UL) & ~3UL)
#endif
#undef CMSG_NXTHDR
#define CMSG_NXTHDR(mhdr, cmsg)                                    \
    (((char *)(cmsg) + (cmsg)->cmsg_len + sizeof(struct cmsghdr) > \
      (char *)(mhdr)->msg_control + (mhdr)->msg_controllen)        \
         ? (struct cmsghdr *)NULL                                  \
         : (struct cmsghdr *)((char *)(cmsg) + ALIGN((cmsg)->cmsg_len)))
#undef CMSG_SPACE
#undef CMSG_LEN
#define CMSG_SPACE(len) (ALIGN(sizeof(struct cmsghdr)) + ALIGN(len))
#define CMSG_LEN(len)   (ALIGN(sizeof(struct cmsghdr)) + (len))

/* The BSD structure layout of the other socket addresses and the FreeBSD
   values; AF_INET6 is above the AF_MAX of libnix and newlib. */
#define AF_INET6 28
#undef AF_MAX
#define AF_MAX              29 /* tables indexed by family (belle-sip dns.c) */
#define PF_INET6            AF_INET6
#define IPPROTO_IPV6        41
#define INET6_ADDRSTRLEN    46
#define IPV6_UNICAST_HOPS   4
#define IPV6_MULTICAST_IF   9
#define IPV6_MULTICAST_HOPS 10
#define IPV6_MULTICAST_LOOP 11
#define IPV6_JOIN_GROUP     12
#define IPV6_LEAVE_GROUP    13
#define IPV6_V6ONLY         27
#define IPV6_RECVPKTINFO    36

struct in6_addr {
    union {
        uint8_t u6_addr8[16];
        uint16_t u6_addr16[8];
        uint32_t u6_addr32[4];
    } u6_addr;
};
#define s6_addr   u6_addr.u6_addr8
#define s6_addr16 u6_addr.u6_addr16
#define s6_addr32 u6_addr.u6_addr32

struct sockaddr_in6 {
    uint8_t sin6_len;
    sa_family_t sin6_family;
    in_port_t sin6_port;
    uint32_t sin6_flowinfo;
    struct in6_addr sin6_addr;
    uint32_t sin6_scope_id;
};

struct ipv6_mreq {
    struct in6_addr ipv6mr_multiaddr;
    unsigned int ipv6mr_interface;
};

struct sockaddr_storage {
    uint8_t ss_len;
    sa_family_t ss_family;
    char ss_pad1[6];
    int64_t ss_align;
    char ss_pad2[112];
};

#define IN6ADDR_ANY_INIT                                       \
    {                                                          \
        {                                                      \
            { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } \
        }                                                      \
    }
#define IN6ADDR_LOOPBACK_INIT                                  \
    {                                                          \
        {                                                      \
            { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 } \
        }                                                      \
    }

#define IN6_IS_ADDR_UNSPECIFIED(a)                                                 \
    ((a)->s6_addr32[0] == 0 && (a)->s6_addr32[1] == 0 && (a)->s6_addr32[2] == 0 && \
     (a)->s6_addr32[3] == 0)
#define IN6_IS_ADDR_LOOPBACK(a)                                                    \
    ((a)->s6_addr32[0] == 0 && (a)->s6_addr32[1] == 0 && (a)->s6_addr32[2] == 0 && \
     (a)->s6_addr32[3] == htonl(1))
#define IN6_IS_ADDR_V4MAPPED(a) \
    ((a)->s6_addr32[0] == 0 && (a)->s6_addr32[1] == 0 && (a)->s6_addr32[2] == htonl(0xffff))
#define IN6_IS_ADDR_MULTICAST(a) ((a)->s6_addr[0] == 0xff)
#define IN6_IS_ADDR_LINKLOCAL(a) ((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0x80)
#define IN6_IS_ADDR_SITELOCAL(a) ((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0xc0)

#ifdef __cplusplus
extern "C" {
#endif

/* Defined by libaosnet. */
extern const struct in6_addr in6addr_any;
extern const struct in6_addr in6addr_loopback;

#ifdef __cplusplus
}
#endif

#endif /* AOS_COMPAT_AMITCP_H */
