// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * macOS sampler: one serial utility-QoS queue driven by a dispatch timer
 * with 10% leeway so the kernel can coalesce wakeups. Snapshots are
 * handed to the main queue through a single slot (no per-tick malloc).
 */
#include "pulse_sampler.h"
#include "monitor.h"

#include <dispatch/dispatch.h>
#include <os/lock.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct PulseSampler {
    dispatch_queue_t queue;
    dispatch_source_t timer;
    MonitorContext ctx;

    os_unfair_lock lock;
    MonitorSnapshot pending;
    int delivery_scheduled;
    PulseSnapshotCallback callback;   /* guarded by lock */
    void *user_data;

    /* Optional per-process job (all guarded by lock). `table` is only ever
     * sampled/reset on `queue`, never touched from the UI thread, so there
     * is no data race on the table itself despite the pointer being set
     * from the UI thread. */
    PulseProcTable *table;
    size_t top_n;
    PulseProcsCallback procs_cb;
    /* Bumped on every pulse_sampler_set_procs() call. A tick in flight
     * captures the generation along with the rest of the config and only
     * publishes its result if the generation still matches afterwards, so
     * a top_n/table change never lets a stale in-flight result land after
     * the reconfigure. */
    unsigned procs_gen;
    PulseProcEntry procs_cpu[PULSE_PROCS_MAX_TOP];
    PulseProcEntry procs_mem[PULSE_PROCS_MAX_TOP];
    size_t procs_cpu_count;
    size_t procs_mem_count;
    MonitorResult procs_result;
    int procs_ready;

    /* Optional per-app network job (guarded by lock), same scheme as procs. */
    PulseNetAppTable *net_table;
    size_t net_top_n;
    PulseNetAppsCallback net_cb;
    unsigned net_gen;
    PulseNetAppEntry net[PULSE_NETAPPS_MAX_TOP];
    size_t net_count;
    MonitorResult net_result;
    int net_ready;

    int snapshot_ready;

    atomic_int reset_requested;
    int started;
};

static void deliver_on_main(void *context)
{
    PulseSampler *s = context;
    MonitorSnapshot copy;
    PulseSnapshotCallback callback;
    PulseProcEntry cpu_copy[PULSE_PROCS_MAX_TOP];
    PulseProcEntry mem_copy[PULSE_PROCS_MAX_TOP];
    size_t cpu_count = 0, mem_count = 0;
    MonitorResult procs_result = MONITOR_OK;
    PulseProcsCallback procs_cb = NULL;
    int procs_ready;
    PulseNetAppEntry net_copy[PULSE_NETAPPS_MAX_TOP];
    size_t net_count = 0;
    MonitorResult net_result = MONITOR_OK;
    PulseNetAppsCallback net_cb = NULL;
    int net_ready;
    int snap_ready;

    os_unfair_lock_lock(&s->lock);
    copy = s->pending;
    s->delivery_scheduled = 0;
    callback = s->callback;
    snap_ready = s->snapshot_ready;
    s->snapshot_ready = 0;
    procs_ready = s->procs_ready;
    if (procs_ready) {
        memcpy(cpu_copy, s->procs_cpu, s->procs_cpu_count * sizeof(PulseProcEntry));
        memcpy(mem_copy, s->procs_mem, s->procs_mem_count * sizeof(PulseProcEntry));
        cpu_count = s->procs_cpu_count;
        mem_count = s->procs_mem_count;
        procs_result = s->procs_result;
        procs_cb = s->procs_cb;
        s->procs_ready = 0;
    }
    net_ready = s->net_ready;
    if (net_ready) {
        memcpy(net_copy, s->net, s->net_count * sizeof(PulseNetAppEntry));
        net_count = s->net_count;
        net_result = s->net_result;
        net_cb = s->net_cb;
        s->net_ready = 0;
    }
    os_unfair_lock_unlock(&s->lock);

    if (snap_ready && callback)
        callback(&copy, s->user_data);
    if (procs_ready && procs_cb)
        procs_cb(cpu_copy, cpu_count, mem_copy, mem_count, procs_result, s->user_data);
    if (net_ready && net_cb)
        net_cb(net_copy, net_count, net_result, s->user_data);
}

static void sample_tick(void *context)
{
    PulseSampler *s = context;
    MonitorSnapshot snapshot;
    int schedule;
    PulseProcTable *table;
    size_t top_n;
    PulseProcsCallback procs_cb;
    unsigned gen;
    PulseNetAppTable *net_table;
    size_t net_top_n;
    PulseNetAppsCallback net_cb;
    unsigned net_gen;

    if (atomic_exchange(&s->reset_requested, 0))
        monitor_reset_deltas(&s->ctx);

    monitor_sample(&s->ctx, &snapshot);

    os_unfair_lock_lock(&s->lock);
    s->pending = snapshot;
    s->snapshot_ready = 1;
    schedule = !s->delivery_scheduled;
    s->delivery_scheduled = 1;
    table = s->table;
    top_n = s->top_n;
    procs_cb = s->procs_cb;
    gen = s->procs_gen;
    net_table = s->net_table;
    net_top_n = s->net_top_n;
    net_cb = s->net_cb;
    net_gen = s->net_gen;
    os_unfair_lock_unlock(&s->lock);

    if (table && procs_cb) {
        PulseProcEntry stack_cpu[PULSE_PROCS_MAX_TOP], stack_mem[PULSE_PROCS_MAX_TOP];
        size_t n_cpu = 0, n_mem = 0;
        MonitorResult presult = proc_table_sample_both(table, stack_cpu, &n_cpu, stack_mem, &n_mem, top_n);

        os_unfair_lock_lock(&s->lock);
        /* Only publish if the config is still the one this sample was taken
         * for; a set_procs() reconfigure while proc_table_sample() ran above
         * bumped procs_gen, and that stale result must not overwrite the
         * pending slot for the new config. */
        if (s->procs_gen == gen) {
            memcpy(s->procs_cpu, stack_cpu, n_cpu * sizeof(PulseProcEntry));
            memcpy(s->procs_mem, stack_mem, n_mem * sizeof(PulseProcEntry));
            s->procs_cpu_count = n_cpu;
            s->procs_mem_count = n_mem;
            s->procs_result = presult;
            s->procs_ready = 1;
        }
        os_unfair_lock_unlock(&s->lock);
    }

    if (schedule)
        dispatch_async_f(dispatch_get_main_queue(), s, deliver_on_main);

    /* Runs after the snapshot is on its way: the NStat query may block up
     * to QUERY_TIMEOUT_NS and must not delay the menu bar text. The two
     * main-queue hops per tick are intentional: the snapshot must not wait
     * for the net query. */
    if (net_table && net_cb) {
        PulseNetAppEntry stack_net[PULSE_NETAPPS_MAX_TOP];
        size_t stack_count = 0;
        int net_schedule = 0;
        MonitorResult nresult = net_apps_sample(net_table, stack_net, net_top_n, &stack_count);

        os_unfair_lock_lock(&s->lock);
        if (s->net_gen == net_gen) {   /* drop results of a reconfigured job */
            memcpy(s->net, stack_net, stack_count * sizeof(PulseNetAppEntry));
            s->net_count = stack_count;
            s->net_result = nresult;
            s->net_ready = 1;
            net_schedule = !s->delivery_scheduled;
            s->delivery_scheduled = 1;
        }
        os_unfair_lock_unlock(&s->lock);
        if (net_schedule)
            dispatch_async_f(dispatch_get_main_queue(), s, deliver_on_main);
    }
}

/* Runs on `queue`, serialized with sample_tick's proc_table_sample calls, so
 * the table is never touched from two threads at once. */
static void reset_procs_table(void *context)
{
    proc_table_reset((PulseProcTable *)context);
}

/* First sample only establishes CPU/network baselines. */
static void prime(void *context)
{
    PulseSampler *s = context;
    MonitorSnapshot discard;
    monitor_sample(&s->ctx, &discard);
}

static void apply_interval(PulseSampler *s, unsigned int interval_sec)
{
    uint64_t ns;

    if (interval_sec == 0)
        interval_sec = 1;
    ns = (uint64_t)interval_sec * NSEC_PER_SEC;
    dispatch_source_set_timer(s->timer, dispatch_time(DISPATCH_TIME_NOW, (int64_t)ns), ns, ns / 10);
}

PulseSampler *pulse_sampler_create(const MonitorBackend *backend,
                                   PulseSnapshotCallback callback, void *user_data)
{
    PulseSampler *s = calloc(1, sizeof(*s));
    dispatch_queue_attr_t attr;

    if (!s)
        return NULL;

    attr = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0);
    s->queue = dispatch_queue_create("com.tmt.utilities.pulse.sampler", attr);
    s->timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, s->queue);
    if (!s->queue || !s->timer) {
        if (s->timer)
            dispatch_release(s->timer);
        if (s->queue)
            dispatch_release(s->queue);
        free(s);
        return NULL;
    }

    monitor_init(&s->ctx, backend);
    s->lock = OS_UNFAIR_LOCK_INIT;
    s->callback = callback;
    s->user_data = user_data;
    atomic_init(&s->reset_requested, 0);

    dispatch_set_context(s->timer, s);
    dispatch_source_set_event_handler_f(s->timer, sample_tick);
    return s;
}

int pulse_sampler_start(PulseSampler *s, unsigned int interval_sec)
{
    if (s->started)
        return 1;
    s->started = 1;
    dispatch_async_f(s->queue, s, prime);
    apply_interval(s, interval_sec);
    dispatch_resume(s->timer);
    return 1;
}

void pulse_sampler_set_interval(PulseSampler *s, unsigned int interval_sec)
{
    apply_interval(s, interval_sec);
}

void pulse_sampler_reset_deltas(PulseSampler *s)
{
    atomic_store(&s->reset_requested, 1);
}

void pulse_sampler_set_procs(PulseSampler *s, PulseProcTable *table,
                             size_t top_n, PulseProcsCallback callback)
{
    int is_new_table;

    if (top_n > PULSE_PROCS_MAX_TOP)
        top_n = PULSE_PROCS_MAX_TOP;
    if (!table || !callback)
        callback = NULL;

    os_unfair_lock_lock(&s->lock);
    /* Only reset the CPU baseline when the table pointer actually changes
     * (including the first enable); a top_n-only change must not flicker
     * cpu_percent to 0 for one tick. */
    is_new_table = callback && table != s->table;
    s->table = callback ? table : NULL;
    s->top_n = top_n;
    s->procs_cb = callback;
    s->procs_gen++;
    s->procs_ready = 0;   /* drop any undelivered result from the old config */
    os_unfair_lock_unlock(&s->lock);

    if (is_new_table)
        dispatch_async_f(s->queue, table, reset_procs_table);
}

/* Runs on `queue`, serialized with net_apps_sample in sample_tick. */
static void reset_net_table(void *context)
{
    net_apps_reset((PulseNetAppTable *)context);
}

void pulse_sampler_set_netapps(PulseSampler *s, PulseNetAppTable *table, size_t top_n,
                               PulseNetAppsCallback callback)
{
    int is_new_table;

    if (top_n > PULSE_NETAPPS_MAX_TOP)
        top_n = PULSE_NETAPPS_MAX_TOP;
    if (!table || !callback)
        callback = NULL;

    os_unfair_lock_lock(&s->lock);
    /* Reset baselines on a new table and on every re-enable after a stop,
     * so no rate spans the time the panel was closed. Evaluated before the
     * fields below are overwritten. */
    is_new_table = callback && (table != s->net_table || s->net_cb == NULL);
    s->net_table = callback ? table : NULL;
    s->net_top_n = top_n;
    s->net_cb = callback;
    s->net_gen++;
    s->net_ready = 0;
    os_unfair_lock_unlock(&s->lock);

    if (is_new_table)
        dispatch_async_f(s->queue, table, reset_net_table);
}

static void free_sampler(void *context)
{
    free(context);
}

static void noop(void *context)
{
    (void)context;
}

void pulse_sampler_destroy(PulseSampler *s)
{
    if (!s)
        return;

    os_unfair_lock_lock(&s->lock);
    s->callback = NULL;
    s->procs_cb = NULL;
    s->net_cb = NULL;
    os_unfair_lock_unlock(&s->lock);

    if (!s->started)
        dispatch_resume(s->timer); /* a suspended source must not be released */
    dispatch_source_cancel(s->timer);
    dispatch_sync_f(s->queue, NULL, noop); /* drain an in-flight tick */
    dispatch_release(s->timer);
    dispatch_release(s->queue);

    /* Runs after any deliver_on_main already queued on the main queue. */
    dispatch_async_f(dispatch_get_main_queue(), s, free_sampler);
}
