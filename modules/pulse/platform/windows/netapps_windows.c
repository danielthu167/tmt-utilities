// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-app network bytes from a real-time ETW session on
 * Microsoft-Windows-Kernel-Network. Send/receive events of TCP and UDP
 * (IPv4 and IPv6) add their byte count to a fixed per-pid table. One ETW
 * consumer thread runs ProcessTrace and only feeds the table (it is not a
 * sampler and never ticks). Without the right to start the session
 * (ERROR_ACCESS_DENIED for a user outside Performance Log Users) `start`
 * returns 0 and `list` returns -1, so the list stays hidden.
 *
 * The event ids and the payload layout (PID at offset 0, size at offset 4,
 * both uint32) come from the provider manifest.
 */
#include "pulse_netapps.h"
#include "calc_windows.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>

#include <stddef.h>
#include <string.h>

#define SESSION_NAME L"TMTPulseNetApps"

/* {7DD42A49-5329-4832-8DFD-43D979153A88} Microsoft-Windows-Kernel-Network */
static const GUID kProviderKernelNetwork =
    { 0x7dd42a49, 0x5329, 0x4832, { 0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88 } };

typedef struct {
    EVENT_TRACE_PROPERTIES props;
    wchar_t name[sizeof(SESSION_NAME) / sizeof(wchar_t)];
} SessionProps;

static SRWLOCK g_lock = SRWLOCK_INIT;
static PulseNetAppCounters g_table[PULSE_NETAPPS_MAX];
static size_t g_count;

static SessionProps g_props;
static TRACEHANDLE g_session;
static TRACEHANDLE g_consumer = INVALID_PROCESSTRACE_HANDLE;
static HANDLE g_thread;
static volatile LONG g_running;

static void init_props(SessionProps *p)
{
    memset(p, 0, sizeof(*p));
    p->props.Wnode.BufferSize = (ULONG)sizeof(*p);
    p->props.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    p->props.Wnode.ClientContext = 1;   /* QueryPerformanceCounter timestamps */
    p->props.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    p->props.LoggerNameOffset = (ULONG)offsetof(SessionProps, name);
}

static VOID WINAPI on_event(PEVENT_RECORD rec)
{
    USHORT id = rec->EventHeader.EventDescriptor.Id;
    const unsigned char *data = (const unsigned char *)rec->UserData;
    int is_tx;
    uint32_t pid, size;

    switch (id) {
    case 10: case 26: case 42: case 58: is_tx = 1; break;
    case 11: case 27: case 43: case 59: is_tx = 0; break;
    default: return;
    }
    if (!data || rec->UserDataLength < 8)
        return;
    memcpy(&pid, data, sizeof(pid));
    memcpy(&size, data + 4, sizeof(size));

    AcquireSRWLockExclusive(&g_lock);
    pulse_win_netapp_add(g_table, &g_count, PULSE_NETAPPS_MAX, (int32_t)pid,
                         is_tx ? 0u : size, is_tx ? size : 0u);
    ReleaseSRWLockExclusive(&g_lock);
}

static DWORD WINAPI consumer_main(LPVOID arg)
{
    (void)arg;
    ProcessTrace(&g_consumer, 1, NULL, NULL);   /* returns when the session stops */
    return 0;
}

static long netapps_list(void *ctx, PulseNetAppCounters *out, size_t capacity)
{
    size_t n;

    (void)ctx;
    if (!g_running)
        return -1;
    AcquireSRWLockShared(&g_lock);
    n = g_count < capacity ? g_count : capacity;
    memcpy(out, g_table, n * sizeof(out[0]));
    ReleaseSRWLockShared(&g_lock);
    return (long)n;
}

static uint64_t netapps_monotonic_ns(void *ctx)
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

static const PulseNetAppSource g_source = { netapps_list, netapps_monotonic_ns, NULL };

const PulseNetAppSource *pulse_netapps_source(void)
{
    return &g_source;
}

static void teardown(void)
{
    init_props(&g_props);
    if (g_session || g_consumer != INVALID_PROCESSTRACE_HANDLE)
        ControlTraceW(g_session, SESSION_NAME, &g_props.props, EVENT_TRACE_CONTROL_STOP);
    if (g_consumer != INVALID_PROCESSTRACE_HANDLE) {
        CloseTrace(g_consumer);
        g_consumer = INVALID_PROCESSTRACE_HANDLE;
    }
    if (g_thread) {
        WaitForSingleObject(g_thread, INFINITE);   /* no callback runs after this */
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    g_session = 0;
}

int pulse_netapps_start(void)
{
    EVENT_TRACE_LOGFILEW logfile;
    ULONG rc;

    if (g_running)
        return 1;

    init_props(&g_props);
    rc = StartTraceW(&g_session, SESSION_NAME, &g_props.props);
    if (rc == ERROR_ALREADY_EXISTS) {   /* stale session of an earlier run */
        init_props(&g_props);
        ControlTraceW(0, SESSION_NAME, &g_props.props, EVENT_TRACE_CONTROL_STOP);
        init_props(&g_props);
        rc = StartTraceW(&g_session, SESSION_NAME, &g_props.props);
    }
    if (rc != ERROR_SUCCESS) {
        g_session = 0;
        return 0;
    }

    if (EnableTraceEx2(g_session, &kProviderKernelNetwork, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                       TRACE_LEVEL_INFORMATION, 0, 0, 0, NULL) != ERROR_SUCCESS) {
        teardown();
        return 0;
    }

    memset(&logfile, 0, sizeof(logfile));
    logfile.LoggerName = (LPWSTR)SESSION_NAME;
    logfile.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    logfile.EventRecordCallback = on_event;
    g_consumer = OpenTraceW(&logfile);
    if (g_consumer == INVALID_PROCESSTRACE_HANDLE) {
        teardown();
        return 0;
    }

    AcquireSRWLockExclusive(&g_lock);
    g_count = 0;
    ReleaseSRWLockExclusive(&g_lock);

    g_thread = CreateThread(NULL, 0, consumer_main, NULL, 0, NULL);
    if (!g_thread) {
        teardown();
        return 0;
    }
    InterlockedExchange(&g_running, 1);
    return 1;
}

void pulse_netapps_stop(void)
{
    if (!g_running)
        return;
    InterlockedExchange(&g_running, 0);
    teardown();
    AcquireSRWLockExclusive(&g_lock);
    g_count = 0;
    memset(g_table, 0, sizeof(g_table));
    ReleaseSRWLockExclusive(&g_lock);
}
