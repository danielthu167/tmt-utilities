// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "calc_windows.h"
#include "metrics_calc.h"

MonitorResult pulse_win_cpu_from_times(const PulseWinCpuTimes *prev, const PulseWinCpuTimes *cur,
                                       CPUStats *out)
{
    uint64_t d_idle, d_kernel, d_user, d_system;

    if (cur->idle < prev->idle || cur->kernel < prev->kernel || cur->user < prev->user)
        return MONITOR_UNAVAILABLE;

    d_idle = cur->idle - prev->idle;
    d_kernel = cur->kernel - prev->kernel;
    d_user = cur->user - prev->user;
    d_system = d_kernel > d_idle ? d_kernel - d_idle : 0;

    return pulse_cpu_from_delta(d_user, d_system, d_idle, out);
}

int pulse_win_interface_included(int hardware_interface, int filter_interface, int connector_present,
                                 int oper_up, uint32_t if_type)
{
    if (!hardware_interface || filter_interface || !connector_present || !oper_up)
        return 0;
    return if_type == PULSE_WIN_IF_TYPE_ETHERNET || if_type == PULSE_WIN_IF_TYPE_IEEE80211;
}

uint64_t pulse_win_ticks_to_ns(uint64_t ticks, uint64_t frequency)
{
    if (frequency == 0)
        return 0;
    /* Split to avoid overflowing ticks * 1e9. */
    return (ticks / frequency) * 1000000000ull + (ticks % frequency) * 1000000000ull / frequency;
}

MonitorResult pulse_win_thermal_to_celsius(const uint32_t *raw, size_t count, int tenths_kelvin,
                                           double *out_celsius)
{
    uint32_t hottest = 0;
    double kelvin, celsius;
    size_t i;

    if (!raw || count == 0)
        return MONITOR_UNAVAILABLE;
    for (i = 0; i < count; i++)
        if (raw[i] > hottest)
            hottest = raw[i];

    kelvin = tenths_kelvin ? (double)hottest / 10.0 : (double)hottest;
    celsius = kelvin - 273.15;
    if (celsius < 1.0 || celsius > 150.0)
        return MONITOR_UNAVAILABLE;
    *out_celsius = celsius;
    return MONITOR_OK;
}

uint64_t pulse_win_filetime_to_ns(uint64_t ticks100ns)
{
    if (ticks100ns > UINT64_MAX / 100u)
        return UINT64_MAX;
    return ticks100ns * 100u;
}

PulseIfKind pulse_win_if_kind(uint32_t if_type)
{
    if (if_type == PULSE_WIN_IF_TYPE_IEEE80211)
        return PULSE_IF_WIFI;
    if (if_type == PULSE_WIN_IF_TYPE_ETHERNET)
        return PULSE_IF_ETHERNET;
    return PULSE_IF_OTHER;
}

static uint64_t saturating_add(uint64_t a, uint64_t b)
{
    return b > UINT64_MAX - a ? UINT64_MAX : a + b;
}

int pulse_win_netapp_add(PulseNetAppCounters *slots, size_t *count, size_t capacity, int32_t pid,
                         uint64_t rx, uint64_t tx)
{
    size_t i;

    for (i = 0; i < *count; i++) {
        if (slots[i].key_pid == pid) {
            slots[i].rx_bytes = saturating_add(slots[i].rx_bytes, rx);
            slots[i].tx_bytes = saturating_add(slots[i].tx_bytes, tx);
            return 1;
        }
    }
    if (*count >= capacity)
        return 0;
    slots[*count].key_pid = pid;
    slots[*count].rx_bytes = rx;
    slots[*count].tx_bytes = tx;
    (*count)++;
    return 1;
}
