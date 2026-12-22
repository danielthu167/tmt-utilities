// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Windows sampler: one worker thread waiting on a waitable timer. Snapshots
 * are handed to the UI thread through a single slot plus PostMessage to a
 * message-only window created on the thread that called create, so the
 * public interface stays platform neutral and no tick allocates.
 *
 * The optional per-process and per-app network jobs run on the same worker
 * right after the snapshot and are delivered through the same message. A job
 * is a (table, top_n, callback) triple guarded by `lock`; its generation
 * counter drops a result that was sampled for a configuration replaced in
 * the meantime.
 */
#include "pulse_sampler.h"
#include "monitor.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#define PULSE_WM_SNAPSHOT (WM_APP + 1)
static const wchar_t kWindowClass[] = L"TMTPulseSamplerWindow";

struct PulseSampler {
    HWND hwnd;
    HANDLE thread;
    HANDLE timer;
    HANDLE stop_event;
    HANDLE interval_event;
    MonitorContext ctx;

    SRWLOCK lock;
    MonitorSnapshot pending;
    int delivery_scheduled;
    PulseSnapshotCallback callback;   /* guarded by lock */
    void *user_data;

    /* Per-process job (guarded by lock). */
    PulseProcTable *procs_table;
    size_t procs_top_n;
    PulseProcsCallback procs_cb;
    unsigned procs_gen;
    int procs_reset;                 /* the worker resets the table's baseline first */
    PulseProcEntry procs_cpu[PULSE_PROCS_MAX_TOP];
    PulseProcEntry procs_mem[PULSE_PROCS_MAX_TOP];
    size_t procs_cpu_count, procs_mem_count;
    MonitorResult procs_result;
    int procs_ready;

    /* Per-app network job (guarded by lock). */
    PulseNetAppTable *net_table;
    size_t net_top_n;
    PulseNetAppsCallback net_cb;
    unsigned net_gen;
    int net_reset;
    PulseNetAppEntry net[PULSE_NETAPPS_MAX_TOP];
    size_t net_count;
    MonitorResult net_result;
    int net_ready;

    volatile LONG interval_sec;
    volatile LONG reset_requested;
    int started;
};

/* Worker only. Samples the configured jobs into the pending slots. */
static void run_jobs(PulseSampler *s, int reset_deltas)
{
    PulseProcTable *procs;
    PulseNetAppTable *net;
    size_t procs_top_n, net_top_n;
    unsigned procs_gen, net_gen;
    int procs_reset, net_reset;

    AcquireSRWLockExclusive(&s->lock);
    procs = s->procs_cb ? s->procs_table : NULL;
    procs_top_n = s->procs_top_n;
    procs_gen = s->procs_gen;
    procs_reset = s->procs_reset;
    s->procs_reset = 0;
    net = s->net_cb ? s->net_table : NULL;
    net_top_n = s->net_top_n;
    net_gen = s->net_gen;
    net_reset = s->net_reset;
    s->net_reset = 0;
    ReleaseSRWLockExclusive(&s->lock);

    if (procs) {
        PulseProcEntry by_cpu[PULSE_PROCS_MAX_TOP], by_mem[PULSE_PROCS_MAX_TOP];
        size_t n_cpu = 0, n_mem = 0;
        MonitorResult r;

        if (procs_reset || reset_deltas)
            proc_table_reset(procs);
        r = proc_table_sample_both(procs, by_cpu, &n_cpu, by_mem, &n_mem, procs_top_n);
        AcquireSRWLockExclusive(&s->lock);
        if (s->procs_gen == procs_gen) {
            memcpy(s->procs_cpu, by_cpu, n_cpu * sizeof(by_cpu[0]));
            memcpy(s->procs_mem, by_mem, n_mem * sizeof(by_mem[0]));
            s->procs_cpu_count = n_cpu;
            s->procs_mem_count = n_mem;
            s->procs_result = r;
            s->procs_ready = 1;
        }
        ReleaseSRWLockExclusive(&s->lock);
    }
    if (net) {
        PulseNetAppEntry entries[PULSE_NETAPPS_MAX_TOP];
        size_t n = 0;
        MonitorResult r;

        if (net_reset || reset_deltas)
            net_apps_reset(net);
        r = net_apps_sample(net, entries, net_top_n, &n);
        AcquireSRWLockExclusive(&s->lock);
        if (s->net_gen == net_gen) {
            memcpy(s->net, entries, n * sizeof(entries[0]));
            s->net_count = n;
            s->net_result = r;
            s->net_ready = 1;
        }
        ReleaseSRWLockExclusive(&s->lock);
    }
}

static void arm_timer(PulseSampler *s)
{
    LONG sec = InterlockedCompareExchange(&s->interval_sec, 0, 0);
    LARGE_INTEGER due;

    if (sec <= 0)
        sec = 1;
    due.QuadPart = -(LONGLONG)sec * 10000000LL;  /* relative, 100 ns units */
    /* 10% tolerance lets Windows coalesce wakeups. */
    SetWaitableTimerEx(s->timer, &due, (LONG)sec * 1000, NULL, NULL, NULL, (ULONG)sec * 100);
}

static DWORD WINAPI worker(LPVOID param)
{
    PulseSampler *s = param;
    HANDLE handles[3] = { s->stop_event, s->interval_event, s->timer };
    MonitorSnapshot snapshot;

    monitor_sample(&s->ctx, &snapshot); /* prime CPU/network baselines */
    arm_timer(s);

    for (;;) {
        DWORD w = WaitForMultipleObjects(3, handles, FALSE, INFINITE);
        int schedule, reset;

        if (w == WAIT_OBJECT_0)
            break;
        if (w == WAIT_OBJECT_0 + 1) {
            arm_timer(s);
            continue;
        }
        if (w != WAIT_OBJECT_0 + 2)
            break;

        reset = InterlockedExchange(&s->reset_requested, 0) != 0;
        if (reset)
            monitor_reset_deltas(&s->ctx);
        monitor_sample(&s->ctx, &snapshot);
        run_jobs(s, reset);

        AcquireSRWLockExclusive(&s->lock);
        s->pending = snapshot;
        schedule = !s->delivery_scheduled;
        s->delivery_scheduled = 1;
        ReleaseSRWLockExclusive(&s->lock);

        if (schedule && !PostMessageW(s->hwnd, PULSE_WM_SNAPSHOT, 0, 0)) {
            AcquireSRWLockExclusive(&s->lock);
            s->delivery_scheduled = 0;
            ReleaseSRWLockExclusive(&s->lock);
        }
    }
    return 0;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == PULSE_WM_SNAPSHOT) {
        PulseSampler *s = (PulseSampler *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        MonitorSnapshot copy;
        PulseSnapshotCallback callback;
        PulseProcsCallback procs_cb = NULL;
        PulseNetAppsCallback net_cb = NULL;
        PulseProcEntry by_cpu[PULSE_PROCS_MAX_TOP], by_mem[PULSE_PROCS_MAX_TOP];
        PulseNetAppEntry net[PULSE_NETAPPS_MAX_TOP];
        size_t n_cpu = 0, n_mem = 0, n_net = 0;
        MonitorResult procs_result = MONITOR_UNAVAILABLE, net_result = MONITOR_UNAVAILABLE;

        if (!s)
            return 0;
        AcquireSRWLockExclusive(&s->lock);
        copy = s->pending;
        s->delivery_scheduled = 0;
        callback = s->callback;
        if (callback && s->procs_ready) {
            procs_cb = s->procs_cb;
            n_cpu = s->procs_cpu_count;
            n_mem = s->procs_mem_count;
            memcpy(by_cpu, s->procs_cpu, n_cpu * sizeof(by_cpu[0]));
            memcpy(by_mem, s->procs_mem, n_mem * sizeof(by_mem[0]));
            procs_result = s->procs_result;
            s->procs_ready = 0;
        }
        if (callback && s->net_ready) {
            net_cb = s->net_cb;
            n_net = s->net_count;
            memcpy(net, s->net, n_net * sizeof(net[0]));
            net_result = s->net_result;
            s->net_ready = 0;
        }
        ReleaseSRWLockExclusive(&s->lock);

        /* Lists first: the snapshot callback may refresh a UI that shows them. */
        if (procs_cb)
            procs_cb(by_cpu, n_cpu, by_mem, n_mem, procs_result, s->user_data);
        if (net_cb)
            net_cb(net, n_net, net_result, s->user_data);
        if (callback)
            callback(&copy, s->user_data);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int register_class(HINSTANCE instance)
{
    WNDCLASSEXW wc;

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

static void close_handles(PulseSampler *s)
{
    if (s->timer)
        CloseHandle(s->timer);
    if (s->stop_event)
        CloseHandle(s->stop_event);
    if (s->interval_event)
        CloseHandle(s->interval_event);
    if (s->hwnd)
        DestroyWindow(s->hwnd);
}

PulseSampler *pulse_sampler_create(const MonitorBackend *backend,
                                   PulseSnapshotCallback callback, void *user_data)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    PulseSampler *s = calloc(1, sizeof(*s));

    if (!s)
        return NULL;
    if (!register_class(instance))
        goto fail;

    s->hwnd = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, instance, NULL);
    s->timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    s->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    s->interval_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!s->hwnd || !s->timer || !s->stop_event || !s->interval_event)
        goto fail;

    SetWindowLongPtrW(s->hwnd, GWLP_USERDATA, (LONG_PTR)s);
    monitor_init(&s->ctx, backend);
    InitializeSRWLock(&s->lock);
    s->callback = callback;
    s->user_data = user_data;
    s->interval_sec = 1;
    return s;

fail:
    close_handles(s);
    free(s);
    return NULL;
}

int pulse_sampler_start(PulseSampler *s, unsigned int interval_sec)
{
    if (s->started)
        return 1;
    InterlockedExchange(&s->interval_sec, (LONG)(interval_sec ? interval_sec : 1));
    s->thread = CreateThread(NULL, 0, worker, s, 0, NULL);
    if (!s->thread)
        return 0;
    SetThreadPriority(s->thread, THREAD_PRIORITY_BELOW_NORMAL);
    s->started = 1;
    return 1;
}

void pulse_sampler_set_interval(PulseSampler *s, unsigned int interval_sec)
{
    InterlockedExchange(&s->interval_sec, (LONG)(interval_sec ? interval_sec : 1));
    SetEvent(s->interval_event);
}

void pulse_sampler_reset_deltas(PulseSampler *s)
{
    InterlockedExchange(&s->reset_requested, 1);
}

void pulse_sampler_set_procs(PulseSampler *s, PulseProcTable *table,
                             size_t top_n, PulseProcsCallback callback)
{
    if (!table || !callback) {
        table = NULL;
        callback = NULL;
    }
    if (top_n > PULSE_PROCS_MAX_TOP)
        top_n = PULSE_PROCS_MAX_TOP;

    AcquireSRWLockExclusive(&s->lock);
    if (table && table != s->procs_table)
        s->procs_reset = 1;   /* the worker owns the table: it resets the baseline */
    if (table != s->procs_table || callback != s->procs_cb) {
        s->procs_gen++;       /* results in flight belong to the old job */
        s->procs_ready = 0;
    }
    s->procs_table = table;
    s->procs_top_n = top_n;
    s->procs_cb = callback;
    ReleaseSRWLockExclusive(&s->lock);
}

void pulse_sampler_set_netapps(PulseSampler *s, PulseNetAppTable *table, size_t top_n,
                               PulseNetAppsCallback callback)
{
    if (!table || !callback) {
        table = NULL;
        callback = NULL;
    }
    if (top_n > PULSE_NETAPPS_MAX_TOP)
        top_n = PULSE_NETAPPS_MAX_TOP;

    AcquireSRWLockExclusive(&s->lock);
    if (table && table != s->net_table)
        s->net_reset = 1;
    if (table != s->net_table || callback != s->net_cb) {
        s->net_gen++;
        s->net_ready = 0;
    }
    s->net_table = table;
    s->net_top_n = top_n;
    s->net_cb = callback;
    ReleaseSRWLockExclusive(&s->lock);
}

void pulse_sampler_destroy(PulseSampler *s)
{
    if (!s)
        return;

    AcquireSRWLockExclusive(&s->lock);
    s->callback = NULL;
    ReleaseSRWLockExclusive(&s->lock);

    if (s->thread) {
        SetEvent(s->stop_event);
        WaitForSingleObject(s->thread, INFINITE);
        CloseHandle(s->thread);
    }
    CancelWaitableTimer(s->timer);
    /* Destroying the window discards any PULSE_WM_SNAPSHOT still queued. */
    SetWindowLongPtrW(s->hwnd, GWLP_USERDATA, 0);
    close_handles(s);
    free(s);
}
