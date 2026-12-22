// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Network byte counters from GetIfTable2 (64-bit InOctets/OutOctets).
 *
 * Interface strategy: physical (HardwareInterface) interfaces that are up,
 * have a connector present, are not an NDIS filter-layer row, and are of
 * type Ethernet or Wi-Fi. Loopback, tunnels, VPN and Hyper-V virtual
 * adapters are excluded, so VPN traffic is counted once on the physical
 * interface. NDIS filter-layer rows (e.g. "-WFP Native MAC Layer
 * LightWeight Filter-0000", "-QoS Packet Scheduler-0000") are also
 * excluded: GetIfTable2 returns one such row per physical adapter with the
 * same Type/OperStatus/HardwareInterface and near identical octets but a
 * distinct InterfaceIndex, which would otherwise count the same traffic
 * 2-4x. Totals are accumulated per InterfaceIndex (net_accum.h).
 *
 * GetIfTable2 allocates its table on every call and FreeMibTable releases
 * it: the spec mandates this API, and it is the one per-tick allocation in
 * the Windows backend (a few KB, once per refresh interval).
 */
#include "platform_windows.h"
#include "calc_windows.h"
#include "net_accum.h"

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

/* CMake 3.20 does not pass /std:c11 to MSVC, so _Static_assert is not
 * relied upon here; these file-scope typedefs fail to compile instead if
 * the ifType constants ever drift from <ipifcons.h>. */
typedef char pulse_check_ethernet[(PULSE_WIN_IF_TYPE_ETHERNET == IF_TYPE_ETHERNET_CSMACD) ? 1 : -1];
typedef char pulse_check_ieee80211[(PULSE_WIN_IF_TYPE_IEEE80211 == IF_TYPE_IEEE80211) ? 1 : -1];
typedef char pulse_check_loopback[(PULSE_WIN_IF_TYPE_LOOPBACK == IF_TYPE_SOFTWARE_LOOPBACK) ? 1 : -1];

static PulseIfCounters g_ifs[PULSE_NET_MAX_INTERFACES];
static PulseNetAccumulator g_acc;
static int g_acc_ready = 0;

MonitorResult pulse_win_network_get_stats(NetworkStats *stats)
{
    MIB_IF_TABLE2 *table = NULL;
    size_t n_ifs = 0;
    ULONG i;

    if (!g_acc_ready) {
        pulse_net_accum_init(&g_acc);
        g_acc_ready = 1;
    }
    if (GetIfTable2(&table) != NO_ERROR)
        return MONITOR_ERROR;

    for (i = 0; i < table->NumEntries && n_ifs < PULSE_NET_MAX_INTERFACES; i++) {
        const MIB_IF_ROW2 *row = &table->Table[i];
        if (!pulse_win_interface_included(row->InterfaceAndOperStatusFlags.HardwareInterface,
                                          row->InterfaceAndOperStatusFlags.FilterInterface,
                                          row->InterfaceAndOperStatusFlags.ConnectorPresent,
                                          row->OperStatus == IfOperStatusUp, row->Type))
            continue;
        g_ifs[n_ifs].index = row->InterfaceIndex;
        g_ifs[n_ifs].rx_bytes = row->InOctets;
        g_ifs[n_ifs].tx_bytes = row->OutOctets;
        n_ifs++;
    }
    FreeMibTable(table);

    pulse_net_accum_update(&g_acc, g_ifs, n_ifs);
    stats->rx_bytes_total = g_acc.rx_total;
    stats->tx_bytes_total = g_acc.tx_total;
    return MONITOR_OK;
}
