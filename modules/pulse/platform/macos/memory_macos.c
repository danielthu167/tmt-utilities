// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Memory usage matching Activity Monitor's "Memory Used":
 *   used = app memory (internal - purgeable) + wired + compressed
 * "total - free" would count file cache (inactive/speculative) as used.
 *
 * Memory pressure = wired + compressed: memory the system cannot hand back
 * quickly. Same basis as iStat Menus' "Pressure" (verified against its
 * App/Wired/Compressed breakdown).
 */
#include "platform_macos.h"
#include "metrics_calc.h"

#include <mach/mach.h>
#include <mach/vm_page_size.h>
#include <sys/sysctl.h>

static mach_port_t g_host = MACH_PORT_NULL;
static uint64_t g_total_bytes = 0;

MonitorResult pulse_macos_memory_get_stats(MemoryStats *stats)
{
    vm_statistics64_data_t vm;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    uint64_t page = (uint64_t)vm_kernel_page_size;
    uint64_t app_pages, fixed_pages;
    MonitorResult result;

    if (g_total_bytes == 0) {
        size_t len = sizeof(g_total_bytes);
        if (sysctlbyname("hw.memsize", &g_total_bytes, &len, NULL, 0) != 0) {
            g_total_bytes = 0;
            return MONITOR_ERROR;
        }
    }
    if (g_host == MACH_PORT_NULL)
        g_host = mach_host_self();

    if (host_statistics64(g_host, HOST_VM_INFO64, (host_info64_t)&vm, &count) != KERN_SUCCESS)
        return MONITOR_ERROR;

    app_pages = vm.internal_page_count > vm.purgeable_count
              ? (uint64_t)vm.internal_page_count - vm.purgeable_count
              : 0;
    fixed_pages = (uint64_t)vm.wire_count + vm.compressor_page_count;

    result = pulse_memory_from_used(g_total_bytes, (app_pages + fixed_pages) * page, stats);
    if (result == MONITOR_OK)
        stats->pressure_percent = pulse_memory_pressure_percent(g_total_bytes, fixed_pages * page);
    return result;
}
