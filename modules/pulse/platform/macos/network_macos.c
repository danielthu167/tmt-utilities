// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Network byte counters from sysctl(NET_RT_IFLIST2): if_msghdr2 carries
 * 64-bit counters (getifaddrs' if_data is 32-bit and wraps at 4 GiB).
 *
 * Interface strategy: count only the primary (default-route) interface,
 * resolved via SCDynamicStore and cached for PRIMARY_REFRESH_NS so the hot
 * path never hits the store. Without a known primary (offline, lookup
 * failed, primary not up) fall back to interfaces that are up + running,
 * not loopback, of type IFT_ETHER (Wi-Fi and Ethernet), excluding
 * virtual/peer-to-peer ones (net_select.h). Totals are accumulated per
 * interface (net_accum.h), so a primary switch or a change of the counted
 * set never adds an interface's lifetime count.
 * Note: the "ap" prefix also excludes any future interface named "ap*".
 */
#include "platform_macos.h"
#include "net_accum.h"
#include "net_select.h"

#include <errno.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <net/route.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <time.h>

static char *g_buf = NULL;
static size_t g_cap = 0;

/* Per-interface deltas, so an interface coming up never adds its lifetime count. */
static PulseIfCounters g_ifs[PULSE_NET_MAX_INTERFACES];
static PulseNetAccumulator g_acc;
static int g_acc_ready = 0;

/* Cached primary interface name ("" when unknown), refreshed at low rate. */
#define PRIMARY_REFRESH_NS (5ull * 1000000000ull)
static char g_primary[PULSE_NET_IFNAME_CAP];
static uint64_t g_primary_at = 0;
static int g_primary_ready = 0;

static void refresh_primary(void)
{
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);

    if (g_primary_ready && now - g_primary_at < PRIMARY_REFRESH_NS)
        return;
    if (!pulse_macos_copy_primary_interface(g_primary))
        g_primary[0] = '\0';
    g_primary_at = now;
    g_primary_ready = 1;
}

static int is_up(unsigned int flags)
{
    return (flags & IFF_UP) && (flags & IFF_RUNNING) && !(flags & IFF_LOOPBACK);
}

int pulse_macos_interface_included(const char *name, unsigned int flags, unsigned char type)
{
    return is_up(flags) && type == IFT_ETHER && !pulse_net_name_blocked(name);
}

static int read_iflist(size_t *out_len)
{
    int mib[6] = { CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0 };
    int attempt;

    for (attempt = 0; attempt < 3; attempt++) {
        size_t len = 0;
        if (sysctl(mib, 6, NULL, &len, NULL, 0) != 0)
            return -1;
        if (len > g_cap) {
            size_t cap = len + len / 4 + 1024;
            char *grown = realloc(g_buf, cap);
            if (!grown)
                return -1;
            g_buf = grown;
            g_cap = cap;
        }
        len = g_cap;
        if (sysctl(mib, 6, g_buf, &len, NULL, 0) == 0) {
            *out_len = len;
            return 0;
        }
        if (errno != ENOMEM)
            return -1;
    }
    return -1;
}

/* Next RTM_IFINFO2 record at or after *p with its BSD name; advances *p. */
static const struct if_msghdr2 *next_ifinfo(const char **p, const char *end, char name[IFNAMSIZ])
{
    while (*p + sizeof(struct if_msghdr) <= end) {
        const struct if_msghdr *ifm = (const struct if_msghdr *)(const void *)*p;
        const char *at = *p;

        if (ifm->ifm_msglen == 0)
            return NULL;
        *p += ifm->ifm_msglen;

        if (ifm->ifm_type == RTM_IFINFO2 &&
            at + sizeof(struct if_msghdr2) + sizeof(struct sockaddr_dl) <= end) {
            const struct if_msghdr2 *m2 = (const struct if_msghdr2 *)(const void *)at;
            const struct sockaddr_dl *sdl = (const struct sockaddr_dl *)(const void *)(m2 + 1);

            if (sdl->sdl_family == AF_LINK) {
                size_t n = sdl->sdl_nlen < IFNAMSIZ - 1 ? sdl->sdl_nlen : IFNAMSIZ - 1;
                memcpy(name, sdl->sdl_data, n);
                name[n] = '\0';
                return m2;
            }
        }
    }
    return NULL;
}

MonitorResult pulse_macos_network_get_stats(NetworkStats *stats)
{
    size_t len = 0, n_ifs = 0;
    const struct if_msghdr2 *m2;
    const char *p, *end;
    char name[IFNAMSIZ];
    int primary_present = 0;

    if (!g_acc_ready) {
        pulse_net_accum_init(&g_acc);
        g_acc_ready = 1;
    }
    refresh_primary();
    if (read_iflist(&len) != 0)
        return MONITOR_ERROR;
    end = g_buf + len;

    if (g_primary[0] != '\0') {
        for (p = g_buf; !primary_present && (m2 = next_ifinfo(&p, end, name)) != NULL; ) {
            if (strncmp(name, g_primary, sizeof(g_primary)) == 0 && is_up((unsigned int)m2->ifm_flags))
                primary_present = 1;
        }
    }

    for (p = g_buf; n_ifs < PULSE_NET_MAX_INTERFACES && (m2 = next_ifinfo(&p, end, name)) != NULL; ) {
        unsigned int flags = (unsigned int)m2->ifm_flags;
        int eligible = pulse_macos_interface_included(name, flags, m2->ifm_data.ifi_type);

        if (!pulse_net_counts_interface(name, eligible, g_primary, primary_present))
            continue;
        g_ifs[n_ifs].index = m2->ifm_index;
        g_ifs[n_ifs].rx_bytes = m2->ifm_data.ifi_ibytes;
        g_ifs[n_ifs].tx_bytes = m2->ifm_data.ifi_obytes;
        n_ifs++;
    }

    pulse_net_accum_update(&g_acc, g_ifs, n_ifs);
    stats->rx_bytes_total = g_acc.rx_total;
    stats->tx_bytes_total = g_acc.tx_total;
    return MONITOR_OK;
}
