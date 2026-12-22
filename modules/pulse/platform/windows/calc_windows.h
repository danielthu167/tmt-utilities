// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Portable Windows helpers: pure arithmetic and filtering with no
 * <windows.h>, so they build and are unit-tested on every OS.
 */
#ifndef TMT_PULSE_CALC_WINDOWS_H
#define TMT_PULSE_CALC_WINDOWS_H

#include "monitor_types.h"
#include "net_apps.h"
#include "pulse_netinfo.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* IANA ifType values as used by MIB_IF_ROW2::Type (ipifcons.h). */
#define PULSE_WIN_IF_TYPE_ETHERNET  6u
#define PULSE_WIN_IF_TYPE_LOOPBACK  24u
#define PULSE_WIN_IF_TYPE_IEEE80211 71u

/* GetSystemTimes values in 100 ns units. kernel already includes idle. */
typedef struct {
    uint64_t idle;
    uint64_t kernel;
    uint64_t user;
} PulseWinCpuTimes;

MonitorResult pulse_win_cpu_from_times(const PulseWinCpuTimes *prev, const PulseWinCpuTimes *cur,
                                       CPUStats *out);

/* 1 when an interface should be counted for upload/download. Excludes
 * non-hardware (virtual/tunnel) interfaces, NDIS filter-layer rows
 * (filter_interface set: e.g. "-WFP Native MAC Layer LightWeight
 * Filter-0000", "-QoS Packet Scheduler-0000", which shadow a physical
 * adapter with the same Type/OperStatus/HardwareInterface and near
 * identical octets at a distinct InterfaceIndex, causing 2-4x
 * over-counting if not excluded), interfaces with no connector present,
 * interfaces that are down, and types other than Ethernet or Wi-Fi. */
int pulse_win_interface_included(int hardware_interface, int filter_interface, int connector_present,
                                 int oper_up, uint32_t if_type);

/* QueryPerformanceCounter ticks to nanoseconds; 0 when frequency is 0. */
uint64_t pulse_win_ticks_to_ns(uint64_t ticks, uint64_t frequency);

/* Hottest of `count` thermal-zone readings converted to degrees Celsius.
 * `raw` is Kelvin (tenths_kelvin = 0) or tenths of Kelvin (tenths_kelvin != 0).
 * MONITOR_UNAVAILABLE when count is 0 or the hottest value is outside 1..150 C. */
MonitorResult pulse_win_thermal_to_celsius(const uint32_t *raw, size_t count, int tenths_kelvin,
                                           double *out_celsius);

/* FILETIME ticks (100 ns) to nanoseconds, saturating at UINT64_MAX. */
uint64_t pulse_win_filetime_to_ns(uint64_t ticks100ns);

/* ifType to the UI interface kind (Wi-Fi, Ethernet, anything else OTHER). */
PulseIfKind pulse_win_if_kind(uint32_t if_type);

/* Adds rx/tx bytes to the slot of `pid`, creating it when absent. Counters
 * saturate at UINT64_MAX. Returns 0 (event dropped) when the table is full. */
int pulse_win_netapp_add(PulseNetAppCounters *slots, size_t *count, size_t capacity, int32_t pid,
                         uint64_t rx, uint64_t tx);

#ifdef __cplusplus
}
#endif

#endif
