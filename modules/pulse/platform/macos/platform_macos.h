// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Internal macOS backend functions. All are driven only by the single
 * sampling worker, so their static delta state needs no locking.
 */
#ifndef TMT_PULSE_PLATFORM_MACOS_H
#define TMT_PULSE_PLATFORM_MACOS_H

#include "monitor_types.h"
#include "net_select.h"

MonitorResult pulse_macos_cpu_get_stats(CPUStats *stats);
MonitorResult pulse_macos_memory_get_stats(MemoryStats *stats);
MonitorResult pulse_macos_network_get_stats(NetworkStats *stats);
MonitorResult pulse_macos_temperature_get_cpu(TemperatureStats *stats);

/* 1 when an interface belongs to the fallback set counted for upload/download
 * while no primary interface is known (up + running, Ethernet type, not blocked). */
int pulse_macos_interface_included(const char *name, unsigned int flags, unsigned char type);

/* Fills `out` with the primary interface's BSD name via SCDynamicStore.
 * Returns 1 on success, 0 when there is none. Not for the per-tick path. */
int pulse_macos_copy_primary_interface(char out[PULSE_NET_IFNAME_CAP]);

#endif
