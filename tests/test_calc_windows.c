// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "calc_windows.h"
#include "test_util.h"

int main(void)
{
    PulseWinCpuTimes prev = { 1000, 1500, 500 };  /* idle, kernel (incl. idle), user */
    PulseWinCpuTimes cur;
    CPUStats cpu;

    /* kernel includes idle: busy = (kernel - idle) + user. */
    cur = (PulseWinCpuTimes){ 1600, 2200, 800 };  /* d_idle 600, d_kernel 700, d_user 300 */
    CHECK(pulse_win_cpu_from_times(&prev, &cur, &cpu) == MONITOR_OK);
    CHECK_NEAR(cpu.total_usage, 40.0, 1e-9);      /* (100 + 300) / 1000 */
    CHECK_NEAR(cpu.system_usage, 10.0, 1e-9);
    CHECK_NEAR(cpu.user_usage, 30.0, 1e-9);
    CHECK_NEAR(cpu.idle_usage, 60.0, 1e-9);

    /* No time elapsed. */
    CHECK(pulse_win_cpu_from_times(&prev, &prev, &cpu) == MONITOR_UNAVAILABLE);

    /* Counters going backwards (should never happen) are rejected. */
    cur = (PulseWinCpuTimes){ 900, 2200, 800 };
    CHECK(pulse_win_cpu_from_times(&prev, &cur, &cpu) == MONITOR_UNAVAILABLE);

    /* d_idle > d_kernel is inconsistent: system clamps to 0 instead of wrapping. */
    cur = (PulseWinCpuTimes){ 1800, 1600, 600 };  /* d_idle 800, d_kernel 100, d_user 100 */
    CHECK(pulse_win_cpu_from_times(&prev, &cur, &cpu) == MONITOR_OK);
    CHECK_NEAR(cpu.system_usage, 0.0, 1e-9);
    CHECK(cpu.total_usage >= 0.0 && cpu.total_usage <= 100.0);

    /* Interface filter: physical, no filter layer, connector present, up,
     * Ethernet or Wi-Fi only. */
    CHECK(pulse_win_interface_included(1, 0, 1, 1, PULSE_WIN_IF_TYPE_ETHERNET) == 1);
    CHECK(pulse_win_interface_included(1, 0, 1, 1, PULSE_WIN_IF_TYPE_IEEE80211) == 1);
    CHECK(pulse_win_interface_included(0, 0, 1, 1, PULSE_WIN_IF_TYPE_ETHERNET) == 0); /* virtual (Hyper-V, VPN) */
    CHECK(pulse_win_interface_included(1, 0, 1, 0, PULSE_WIN_IF_TYPE_ETHERNET) == 0); /* down */
    CHECK(pulse_win_interface_included(1, 0, 1, 1, PULSE_WIN_IF_TYPE_LOOPBACK) == 0);
    CHECK(pulse_win_interface_included(1, 0, 1, 1, 131) == 0);                        /* tunnel */

    /* NDIS filter-layer rows (e.g. "-WFP Native MAC Layer LightWeight
     * Filter-0000", "-QoS Packet Scheduler-0000") shadow the physical
     * adapter with the same Type/OperStatus/HardwareInterface and near
     * identical octets, at a distinct InterfaceIndex: excluding them
     * prevents 2-4x over-counting of traffic. */
    CHECK(pulse_win_interface_included(1, 1, 1, 1, PULSE_WIN_IF_TYPE_ETHERNET) == 0); /* filter row */
    CHECK(pulse_win_interface_included(1, 0, 0, 1, PULSE_WIN_IF_TYPE_ETHERNET) == 0); /* no connector */
    CHECK(pulse_win_interface_included(1, 0, 1, 1, PULSE_WIN_IF_TYPE_ETHERNET) == 1); /* physical Ethernet still included */
    CHECK(pulse_win_interface_included(1, 0, 1, 1, PULSE_WIN_IF_TYPE_IEEE80211) == 1); /* physical Wi-Fi still included */

    /* QPC ticks -> ns, exact and without overflow for large counters. */
    CHECK(pulse_win_ticks_to_ns(10000000ull, 10000000ull) == 1000000000ull);
    CHECK(pulse_win_ticks_to_ns(15, 10) == 1500000000ull);
    CHECK(pulse_win_ticks_to_ns(10000000ull * 86400ull * 365ull, 10000000ull) ==
          1000000000ull * 86400ull * 365ull);
    CHECK(pulse_win_ticks_to_ns(123, 0) == 0);

    /* Thermal: hottest zone wins, Kelvin or tenths of Kelvin, 1..150 C only. */
    {
        double c = 0.0;
        uint32_t zones[3] = { 300, 330, 310 };           /* 26.85, 56.85, 36.85 C */
        uint32_t tenths[2] = { 3000, 3231 };             /* 26.85, 49.95 C */
        uint32_t cold = 274, edge = 275;                 /* 0.85 C below range, 1.85 C ok */
        uint32_t hot = 424, top = 423;                   /* 150.85 C above, 149.85 C ok */

        CHECK(pulse_win_thermal_to_celsius(zones, 3, 0, &c) == MONITOR_OK);
        CHECK_NEAR(c, 56.85, 1e-9);
        CHECK(pulse_win_thermal_to_celsius(tenths, 2, 1, &c) == MONITOR_OK);
        CHECK_NEAR(c, 49.95, 1e-9);
        CHECK(pulse_win_thermal_to_celsius(zones, 0, 0, &c) == MONITOR_UNAVAILABLE);
        CHECK(pulse_win_thermal_to_celsius(NULL, 1, 0, &c) == MONITOR_UNAVAILABLE);
        CHECK(pulse_win_thermal_to_celsius(&cold, 1, 0, &c) == MONITOR_UNAVAILABLE);
        CHECK(pulse_win_thermal_to_celsius(&edge, 1, 0, &c) == MONITOR_OK);
        CHECK(pulse_win_thermal_to_celsius(&hot, 1, 0, &c) == MONITOR_UNAVAILABLE);
        CHECK(pulse_win_thermal_to_celsius(&top, 1, 0, &c) == MONITOR_OK);
    }

    /* FILETIME ticks -> ns, saturating. */
    CHECK(pulse_win_filetime_to_ns(0) == 0);
    CHECK(pulse_win_filetime_to_ns(10000000ull) == 1000000000ull);
    CHECK(pulse_win_filetime_to_ns(UINT64_MAX / 100u) == (UINT64_MAX / 100u) * 100u);
    CHECK(pulse_win_filetime_to_ns(UINT64_MAX / 100u + 1u) == UINT64_MAX);

    /* ifType -> kind. */
    CHECK(pulse_win_if_kind(6) == PULSE_IF_ETHERNET);
    CHECK(pulse_win_if_kind(71) == PULSE_IF_WIFI);
    CHECK(pulse_win_if_kind(131) == PULSE_IF_OTHER);
    CHECK(pulse_win_if_kind(0) == PULSE_IF_OTHER);

    /* ETW table: accumulate per pid, saturate, drop when full. */
    {
        PulseNetAppCounters slots[2];
        size_t n = 0;

        CHECK(pulse_win_netapp_add(slots, &n, 2, 10, 100, 0) == 1);
        CHECK(pulse_win_netapp_add(slots, &n, 2, 10, 50, 7) == 1);
        CHECK(n == 1 && slots[0].key_pid == 10 && slots[0].rx_bytes == 150 && slots[0].tx_bytes == 7);
        CHECK(pulse_win_netapp_add(slots, &n, 2, 20, 0, 5) == 1);
        CHECK(pulse_win_netapp_add(slots, &n, 2, 30, 1, 1) == 0);   /* full: dropped */
        CHECK(n == 2);
        CHECK(pulse_win_netapp_add(slots, &n, 2, 20, 0, 5) == 1);   /* existing pid still counted */
        CHECK(slots[1].tx_bytes == 10);
        CHECK(pulse_win_netapp_add(slots, &n, 2, 10, UINT64_MAX, 0) == 1);
        CHECK(slots[0].rx_bytes == UINT64_MAX);
    }

    return TEST_RESULT();
}
