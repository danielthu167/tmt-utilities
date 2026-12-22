// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-process CPU time and working set: EnumProcesses, then per pid
 * OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION) + GetProcessTimes +
 * GetProcessMemoryInfo. Processes that cannot be opened are skipped. All
 * buffers are static; nothing is allocated per call.
 */
#include "pulse_procs.h"
#include "calc_windows.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

/* Pids beyond this many are not listed (a desktop has a few hundred). */
#define PROCS_MAX_PIDS 4096

static DWORD g_pids[PROCS_MAX_PIDS];

static uint64_t filetime_ticks(FILETIME ft)
{
    return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

static long procs_list(void *ctx, PulseProcRaw *raws, size_t capacity)
{
    DWORD bytes = 0;
    size_t total, i, n = 0;

    (void)ctx;
    if (!EnumProcesses(g_pids, sizeof(g_pids), &bytes))
        return -1;
    total = bytes / sizeof(DWORD);

    for (i = 0; i < total; i++) {
        DWORD pid = g_pids[i];
        HANDLE h;
        FILETIME created, exited, kernel, user;
        PROCESS_MEMORY_COUNTERS pmc = {0};
        int ok;

        if (pid == 0 || pid == 4)
            continue;
        h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h)
            continue;
        ok = GetProcessTimes(h, &created, &exited, &kernel, &user) &&
             GetProcessMemoryInfo(h, &pmc, sizeof(pmc));
        CloseHandle(h);
        if (!ok)
            continue;

        if (n < capacity) {
            raws[n].pid = (int32_t)pid;
            raws[n].cpu_time_ns =
                pulse_win_filetime_to_ns(filetime_ticks(kernel) + filetime_ticks(user));
            raws[n].resident_bytes = (uint64_t)pmc.WorkingSetSize;
        }
        n++;   /* may exceed capacity: proc_table grows and retries once */
    }
    return (long)n;
}

static uint64_t procs_monotonic_ns(void *ctx)
{
    static uint64_t frequency;
    LARGE_INTEGER now;

    (void)ctx;
    if (frequency == 0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        frequency = (uint64_t)f.QuadPart;
    }
    QueryPerformanceCounter(&now);
    return pulse_win_ticks_to_ns((uint64_t)now.QuadPart, frequency);
}

static unsigned procs_cpu_count(void *ctx)
{
    DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);

    (void)ctx;
    return n > 0 ? (unsigned)n : 1u;
}

static const PulseProcSource g_source = { procs_list, procs_monotonic_ns, procs_cpu_count, NULL };

const PulseProcSource *pulse_procs_source(void)
{
    return &g_source;
}
