// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Network info for the UI: the interface that carries the lowest-metric
 * default route (GetBestRoute2 to 0.0.0.0) plus its first IPv4 and first
 * global IPv6 address. Not for the hot path.
 */
#include "pulse_netinfo.h"
#include "calc_windows.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ADAPTERS_BUFFER 16384

static ULONG g_stack_buffer[ADAPTERS_BUFFER / sizeof(ULONG)];

static void fill_addresses(const IP_ADAPTER_ADDRESSES *a, PulseNetInfo *info)
{
    const IP_ADAPTER_UNICAST_ADDRESS *u;

    for (u = a->FirstUnicastAddress; u; u = u->Next) {
        const SOCKADDR *sa = u->Address.lpSockaddr;
        if (!sa)
            continue;
        if (sa->sa_family == AF_INET && info->ipv4[0] == '\0') {
            const SOCKADDR_IN *in = (const SOCKADDR_IN *)sa;
            inet_ntop(AF_INET, (void *)&in->sin_addr, info->ipv4, sizeof(info->ipv4));
        } else if (sa->sa_family == AF_INET6 && info->ipv6[0] == '\0') {
            const SOCKADDR_IN6 *in6 = (const SOCKADDR_IN6 *)sa;
            const unsigned char *b = in6->sin6_addr.u.Byte;
            int link_local = b[0] == 0xFE && (b[1] & 0xC0) == 0x80;
            if (!link_local && !IN6_IS_ADDR_LOOPBACK(&in6->sin6_addr))
                inet_ntop(AF_INET6, (void *)&in6->sin6_addr, info->ipv6, sizeof(info->ipv6));
        }
    }
}

MonitorResult pulse_netinfo_get(PulseNetInfo *info)
{
    MIB_IPFORWARD_ROW2 route;
    SOCKADDR_INET dest, src;
    IP_ADAPTER_ADDRESSES *list = (IP_ADAPTER_ADDRESSES *)g_stack_buffer, *heap = NULL, *a;
    ULONG size = sizeof(g_stack_buffer), rc;
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    MonitorResult result = MONITOR_UNAVAILABLE;

    memset(info, 0, sizeof(*info));
    info->kind = PULSE_IF_NONE;

    memset(&dest, 0, sizeof(dest));
    dest.si_family = AF_INET;   /* 0.0.0.0 */
    if (GetBestRoute2(NULL, 0, NULL, &dest, 0, &route, &src) != NO_ERROR)
        return MONITOR_UNAVAILABLE;

    rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, list, &size);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        heap = (IP_ADAPTER_ADDRESSES *)malloc(size);   /* rare, not a hot path */
        if (!heap)
            return MONITOR_UNAVAILABLE;
        list = heap;
        rc = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, list, &size);
    }
    if (rc != NO_ERROR) {
        free(heap);
        return MONITOR_UNAVAILABLE;
    }

    for (a = list; a; a = a->Next) {
        if (a->IfIndex != route.InterfaceIndex)
            continue;
        if (a->OperStatus != IfOperStatusUp)
            break;
        snprintf(info->name, sizeof(info->name), "if%lu", (unsigned long)a->IfIndex);
        info->kind = pulse_win_if_kind((uint32_t)a->IfType);
        fill_addresses(a, info);
        result = MONITOR_OK;
        break;
    }

    free(heap);
    if (result != MONITOR_OK)
        memset(info, 0, sizeof(*info));
    return result;
}
