/* SPDX-License-Identifier: GPL-2.0-only
 * IPv4/IPv6 conntrack snapshot. Never export individual tuples or addresses.
 */
#include <ifaddrs.h>
#include <netinet/in.h>
#include <linux/netlink.h>
#include <linux/netfilter/nfnetlink.h>
#include <linux/netfilter/nfnetlink_conntrack.h>
#include <linux/netfilter/nf_conntrack_common.h>
#include <sys/time.h>
#include <sys/socket.h>

struct ct_count { unsigned hw, sw, candidate, other; };

static const void *attr(const void *ptr, size_t len, unsigned key, size_t *size)
{
    const struct nlattr *a = ptr;
    while (len >= sizeof(*a) && a->nla_len >= NLA_HDRLEN && a->nla_len <= len) {
        if ((a->nla_type & NLA_TYPE_MASK) == key) {
            *size = a->nla_len - NLA_HDRLEN;
            return (const char *)a + NLA_HDRLEN;
        }
        size_t step = NLA_ALIGN(a->nla_len);
        if (step > len) break;
        len -= step;
        a = (const void *)((const char *)a + step);
    }
    return NULL;
}

static bool remote_source(const struct ifaddrs *ifs, int af, const void *data,
                          size_t len, unsigned dir)
{
    size_t n;
    const void *p = attr(data, len, dir, &n);
    if (!p || !ifs) return false;
    p = attr(p, n, CTA_TUPLE_IP, &n);
    if (!p) return false;
    p = attr(p, n, af == AF_INET ? CTA_IP_V4_SRC : CTA_IP_V6_SRC, &n);
    if (!p || n != (af == AF_INET ? 4u : 16u)) return false;
    for (; ifs; ifs = ifs->ifa_next) {
        const struct sockaddr *sa = ifs->ifa_addr;
        if (!sa || sa->sa_family != af) continue;
        const void *addr;
        if (af == AF_INET) addr = &((const struct sockaddr_in *)sa)->sin_addr;
        else addr = &((const struct sockaddr_in6 *)sa)->sin6_addr;
        if (memcmp(p, addr, n) == 0) return false;
    }
    return true;
}

static void classify(struct ct_count *c, unsigned flags, bool endpoints_remote)
{
    if (flags & IPS_HW_OFFLOAD) c->hw++;
    else if (flags & IPS_OFFLOAD) c->sw++;
    else if ((flags & IPS_SEEN_REPLY) && endpoints_remote) c->candidate++;
    else c->other++;
}

/* Netlink reflects IPS_HW_OFFLOAD even without CONFIG_NF_CONNTRACK_PROCFS.
 * Incomplete dumps are discarded, so a timeout cannot look like a zero. */
static bool ct_dump(int fd, struct ifaddrs *ifs, int af, struct ct_count *c)
{
    struct { struct nlmsghdr h; struct nfgenmsg g; } req = {
        .h = { .nlmsg_len = sizeof(req), .nlmsg_seq = af,
            .nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP,
            .nlmsg_type = (NFNL_SUBSYS_CTNETLINK << 8) | IPCTNL_MSG_CT_GET },
        .g = { .nfgen_family = af, .version = NFNETLINK_V0 }
    };
    struct sockaddr_nl kernel = { .nl_family = AF_NETLINK };
    if (sendto(fd, &req, sizeof(req), 0, (void *)&kernel, sizeof(kernel)) < 0)
        return false;
    for (;;) {
        unsigned char buf[65536] __attribute__((aligned(8)));
        socklen_t alen = sizeof(kernel);
        int left = recvfrom(fd, buf, sizeof(buf), MSG_TRUNC, (void *)&kernel, &alen);
        if (left <= 0 || (size_t)left > sizeof(buf) || kernel.nl_pid != 0) return false;
        for (struct nlmsghdr *h = (void *)buf; NLMSG_OK(h, (unsigned)left);
             h = NLMSG_NEXT(h, left)) {
            if (h->nlmsg_seq != (unsigned)af || (h->nlmsg_flags & NLM_F_DUMP_INTR))
                return false;
            if (h->nlmsg_type == NLMSG_DONE) {
                int err = 0;
                if (NLMSG_PAYLOAD(h, 0) >= sizeof(err))
                    memcpy(&err, NLMSG_DATA(h), sizeof(err));
                return !err;
            }
            if (h->nlmsg_type == NLMSG_ERROR || h->nlmsg_len < sizeof(req))
                return false;
            const struct nfgenmsg *g = NLMSG_DATA(h);
            if (g->nfgen_family != af) continue;
            const void *data = g + 1;
            size_t n = h->nlmsg_len - sizeof(req), sz;
            const void *v = attr(data, n, CTA_STATUS, &sz);
            if (!v || sz != 4) return false;
            uint32_t flags;
            memcpy(&flags, v, 4);
            flags = ntohl(flags);
            bool estimate = !(flags & (IPS_OFFLOAD | IPS_HW_OFFLOAD)) &&
                (flags & IPS_SEEN_REPLY) &&
                remote_source(ifs, af, data, n, CTA_TUPLE_ORIG) &&
                remote_source(ifs, af, data, n, CTA_TUPLE_REPLY);
            classify(c, flags, estimate);
        }
        if (left) return false;
    }
}

static bool ct_proc(struct ct_count *counts)
{
    FILE *f = fopen(ROOT "/proc/net/nf_conntrack", "r");
    if (!f) return false;
    char line[4096];
    bool ok = true;
    while (fgets(line,sizeof(line),f)) {
        if (!strchr(line,'\n')) { ok=false; break; }
        if (strncmp(line,"ipv4 ",5) && strncmp(line,"ipv6 ",5)) {
            if (strncmp(line,"ipv4\t",5) && strncmp(line,"ipv6\t",5)) {
                ok=false; break;
            }
        }
        unsigned bits = 0;
        if (strstr(line,"[HW_OFFLOAD]")) bits |= IPS_HW_OFFLOAD;
        if (strstr(line,"[OFFLOAD]")) bits |= IPS_OFFLOAD;
        classify(&counts[line[3]=='6'],bits,false);
    }
    if (ferror(f)) ok=false;
    fclose(f);
    return ok;
}

static void ct_print(void)
{
    struct ifaddrs *ifs = NULL;
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_NETFILTER);
    struct ct_count counts[2] = {0};
    if (fd >= 0) {
        struct timeval tv = { .tv_sec = 1 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        int size = 1024 * 1024;
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
        getifaddrs(&ifs);
    }
    bool netlink = fd >= 0 && ct_dump(fd,ifs,AF_INET,&counts[0]) &&
                   ct_dump(fd,ifs,AF_INET6,&counts[1]);
    if (!netlink) memset(counts,0,sizeof(counts));
    bool ok = netlink || ct_proc(counts);
    printf(",\"ctSource\":\"%s\"",netlink?"netlink":ok?"proc":"none");
    for (int i = 0; i < 2; i++) {
        struct ct_count c = counts[i];
        printf(",\"ct%d\":", i ? 6 : 4);
        if (!ok) {
            fputs("null", stdout);
            continue;
        }
        printf("{\"hw\":%u,\"sw\":%u,\"candidate\":", c.hw, c.sw);
        if (netlink && ifs) printf("%u", c.candidate); else fputs("null", stdout);
        printf(",\"other\":%u}", c.other);
    }
    if (ifs) freeifaddrs(ifs);
    if (fd >= 0) close(fd);
}
