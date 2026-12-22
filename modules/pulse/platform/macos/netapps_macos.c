// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * macOS per-app network source: private NetworkStatistics.framework
 * (the API behind nettop), resolved at runtime with dlopen/dlsym. Any
 * missing symbol -> unavailable (the UI hides the list). No CLI spawning.
 *
 * Threading: NStat blocks run on g_queue; list() runs on the sampling
 * worker; start/stop on the UI thread. Shared tables are guarded by g_lock.
 * Tables are fixed-size statics: no allocation on the sampling path.
 * netapps_list() is not reentrant (static scratch tables): only the single
 * sampler worker may call it.
 */
#include "pulse_netapps.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <errno.h>
#include <os/lock.h>
#include <signal.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>

typedef void *NStatManagerRef;
typedef void *NStatSourceRef;

typedef NStatManagerRef (*ManagerCreateFn)(CFAllocatorRef, dispatch_queue_t,
                                           void (^)(NStatSourceRef, void *));
typedef void (*ManagerFn)(NStatManagerRef);
typedef void (*ManagerQueryFn)(NStatManagerRef, void (^)(void));
typedef void (*SourceDictBlockFn)(NStatSourceRef, void (^)(CFDictionaryRef));
typedef void (*SourceVoidBlockFn)(NStatSourceRef, void (^)(void));
typedef void (*SourceFn)(NStatSourceRef);
typedef pid_t (*ResponsibleFn)(pid_t);

#define MAX_FLOWS 2048
#define MAX_CLOSED 512
#define QUERY_TIMEOUT_NS (500 * NSEC_PER_MSEC)

typedef struct {
    NStatSourceRef src;   /* NULL = free */
    int32_t pid;          /* effective pid (epid when set, else pid), 0 = unknown yet */
    uint64_t rx, tx;      /* cumulative for this flow */
    /* Per-flow baseline, taken the first time list() sees the flow with a
     * known pid: only bytes moved after that count, so a long-lived flow
     * whose pid/counts arrive late cannot inject its lifetime bytes in one
     * tick. Consequence: bytes a new flow moves before its first list()
     * pass are not counted. */
    int baselined;
    uint64_t base_rx, base_tx;
    int has_counts;        /* 1 once a counts dictionary has been applied */
} FlowSlot;

typedef struct {
    int32_t pid;          /* 0 = free */
    uint64_t rx, tx;      /* bytes of flows that already closed */
} ClosedSlot;

static struct {
    int resolved;         /* 0 not tried, 1 ok, -1 failed */
    ManagerCreateFn create;
    ManagerFn destroy, add_tcp, add_udp;
    ManagerQueryFn query_all;
    SourceDictBlockFn set_counts, set_desc;
    SourceVoidBlockFn set_removed;
    SourceFn query_desc;
    ResponsibleFn responsible;   /* optional */
    CFStringRef k_pid, k_epid, k_rx, k_tx;
} g_api;

static os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
static dispatch_queue_t g_queue;
static dispatch_semaphore_t g_query_done;
static NStatManagerRef g_mgr;   /* guarded by g_lock */
static unsigned g_session;      /* bumped by stop; guarded by g_lock */
static FlowSlot g_flows[MAX_FLOWS];
static ClosedSlot g_closed[MAX_CLOSED];
/* list() scratch: per effective pid totals before folding to apps. */
static PulseNetAppCounters g_scratch[MAX_FLOWS];
/* list() scratch: entries copied under g_lock, folded outside it. */
typedef struct {
    int32_t pid;
    int closed_index;     /* -1 = live flow, else index into g_closed */
    uint64_t rx, tx;
} CopyEntry;
static CopyEntry g_copy[MAX_FLOWS + MAX_CLOSED];
static CopyEntry g_dead[MAX_CLOSED];   /* closed slots whose process is gone */

static void *sym(void *handle, const char *name)
{
    return dlsym(handle, name);
}

static int resolve_key(void *handle, const char *name, CFStringRef *out)
{
    CFStringRef *p = (CFStringRef *)sym(handle, name);
    if (!p || !*p)
        return 0;
    *out = *p;   /* data symbol: dereference once */
    return 1;
}

static int resolve_api(void)
{
    void *h;
    if (g_api.resolved)
        return g_api.resolved > 0;
    g_api.resolved = -1;
    h = dlopen("/System/Library/PrivateFrameworks/NetworkStatistics.framework/NetworkStatistics", RTLD_LAZY);
    if (!h)
        return 0;
    g_api.create = (ManagerCreateFn)sym(h, "NStatManagerCreate");
    g_api.destroy = (ManagerFn)sym(h, "NStatManagerDestroy");
    g_api.add_tcp = (ManagerFn)sym(h, "NStatManagerAddAllTCP");
    g_api.add_udp = (ManagerFn)sym(h, "NStatManagerAddAllUDP");
    g_api.query_all = (ManagerQueryFn)sym(h, "NStatManagerQueryAllSources");
    g_api.set_counts = (SourceDictBlockFn)sym(h, "NStatSourceSetCountsBlock");
    g_api.set_desc = (SourceDictBlockFn)sym(h, "NStatSourceSetDescriptionBlock");
    g_api.set_removed = (SourceVoidBlockFn)sym(h, "NStatSourceSetRemovedBlock");
    g_api.query_desc = (SourceFn)sym(h, "NStatSourceQueryDescription");
    g_api.responsible = (ResponsibleFn)dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid");
    if (!g_api.create || !g_api.destroy || !g_api.add_tcp || !g_api.add_udp || !g_api.query_all ||
        !g_api.set_counts || !g_api.set_desc || !g_api.set_removed || !g_api.query_desc)
        return 0;
    if (!resolve_key(h, "kNStatSrcKeyPID", &g_api.k_pid) || !resolve_key(h, "kNStatSrcKeyEPID", &g_api.k_epid) ||
        !resolve_key(h, "kNStatSrcKeyRxBytes", &g_api.k_rx) || !resolve_key(h, "kNStatSrcKeyTxBytes", &g_api.k_tx))
        return 0;
    g_api.resolved = 1;
    return 1;
}

static int dict_u64(CFDictionaryRef d, CFStringRef key, uint64_t *out)
{
    CFTypeRef v = CFDictionaryGetValue(d, key);
    int64_t value = 0;
    if (!v || CFGetTypeID(v) != CFNumberGetTypeID())
        return 0;
    if (!CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &value) || value < 0)
        return 0;
    *out = (uint64_t)value;
    return 1;
}

/* Caller holds g_lock. */
static FlowSlot *flow_for(NStatSourceRef src, int create)
{
    size_t i;
    FlowSlot *free_slot = NULL;
    for (i = 0; i < MAX_FLOWS; i++) {
        if (g_flows[i].src == src)
            return &g_flows[i];
        if (!free_slot && !g_flows[i].src)
            free_slot = &g_flows[i];
    }
    if (create && free_slot) {
        memset(free_slot, 0, sizeof(*free_slot));
        free_slot->src = src;
        return free_slot;
    }
    return NULL;
}

/* Caller holds g_lock. */
static void fold_closed(int32_t pid, uint64_t rx, uint64_t tx)
{
    size_t i;
    ClosedSlot *free_slot = NULL;
    if (pid <= 0 || (rx == 0 && tx == 0))
        return;
    for (i = 0; i < MAX_CLOSED; i++) {
        if (g_closed[i].pid == pid) {
            g_closed[i].rx += rx;
            g_closed[i].tx += tx;
            return;
        }
        if (!free_slot && g_closed[i].pid == 0)
            free_slot = &g_closed[i];
    }
    if (free_slot) {
        free_slot->pid = pid;
        free_slot->rx = rx;
        free_slot->tx = tx;
    }
}

static void on_source_added(NStatSourceRef src, unsigned session)
{
    os_unfair_lock_lock(&g_lock);
    if (session != g_session || !flow_for(src, 1)) {
        os_unfair_lock_unlock(&g_lock);
        return;   /* stale session or flow table full: ignore this flow */
    }
    os_unfair_lock_unlock(&g_lock);

    g_api.set_desc(src, ^(CFDictionaryRef d) {
        uint64_t pid = 0, epid = 0;
        if (!d)
            return;
        dict_u64(d, g_api.k_pid, &pid);
        dict_u64(d, g_api.k_epid, &epid);
        os_unfair_lock_lock(&g_lock);
        FlowSlot *f = session == g_session ? flow_for(src, 0) : NULL;
        if (pid > INT32_MAX)
            pid = 0;   /* out of range: treat as unknown */
        if (epid > INT32_MAX)
            epid = 0;
        if (f)
            f->pid = (int32_t)(epid ? epid : pid);
        os_unfair_lock_unlock(&g_lock);
    });
    g_api.set_counts(src, ^(CFDictionaryRef d) {
        uint64_t rx = 0, tx = 0;
        if (!d)
            return;
        dict_u64(d, g_api.k_rx, &rx);
        dict_u64(d, g_api.k_tx, &tx);
        os_unfair_lock_lock(&g_lock);
        FlowSlot *f = session == g_session ? flow_for(src, 0) : NULL;
        if (f) {
            if (rx > f->rx) f->rx = rx;
            if (tx > f->tx) f->tx = tx;
            f->has_counts = 1;
        }
        os_unfair_lock_unlock(&g_lock);
    });
    g_api.set_removed(src, ^{
        os_unfair_lock_lock(&g_lock);
        FlowSlot *f = session == g_session ? flow_for(src, 0) : NULL;
        if (f) {
            if (f->baselined)
                fold_closed(f->pid, f->rx >= f->base_rx ? f->rx - f->base_rx : 0,
                            f->tx >= f->base_tx ? f->tx - f->base_tx : 0);
            memset(f, 0, sizeof(*f));
        }
        os_unfair_lock_unlock(&g_lock);
    });
    g_api.query_desc(src);
}

static uint64_t netapps_monotonic_ns(void *ctx)
{
    (void)ctx;
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

/* Adds bytes to the entry for `key` in out[0..*n). */
static void add_to(PulseNetAppCounters *out, size_t *n, size_t cap, int32_t key, uint64_t rx, uint64_t tx)
{
    size_t i;
    for (i = 0; i < *n; i++) {
        if (out[i].key_pid == key) {
            out[i].rx_bytes += rx;
            out[i].tx_bytes += tx;
            return;
        }
    }
    if (*n < cap) {
        out[*n].key_pid = key;
        out[*n].rx_bytes = rx;
        out[*n].tx_bytes = tx;
        (*n)++;
    }
}

static long netapps_list(void *ctx, PulseNetAppCounters *out, size_t capacity)
{
    NStatManagerRef mgr;
    size_t i, ncopy = 0, ndead = 0, npids = 0, napps = 0;
    (void)ctx;

    os_unfair_lock_lock(&g_lock);
    mgr = g_mgr;
    os_unfair_lock_unlock(&g_lock);
    if (!mgr || !g_query_done)
        return -1;

    /* Drop a stale signal from a query that timed out earlier. */
    while (dispatch_semaphore_wait(g_query_done, DISPATCH_TIME_NOW) == 0) {
    }
    /* Issue the query on the NStat queue: destroy_on_queue is serialized
     * there, so the manager cannot be destroyed while the query starts. */
    dispatch_sync(g_queue, ^{
        os_unfair_lock_lock(&g_lock);
        NStatManagerRef live = g_mgr;
        os_unfair_lock_unlock(&g_lock);
        if (live)
            g_api.query_all(live, ^{ dispatch_semaphore_signal(g_query_done); });
        else
            dispatch_semaphore_signal(g_query_done);
    });
    dispatch_semaphore_wait(g_query_done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)QUERY_TIMEOUT_NS));

    os_unfair_lock_lock(&g_lock);
    if (!g_mgr) {
        os_unfair_lock_unlock(&g_lock);
        return -1;
    }
    /* Under the lock only apply baselines (mutates slots) and copy. */
    for (i = 0; i < MAX_FLOWS; i++) {
        FlowSlot *f = &g_flows[i];
        if (!f->src || f->pid <= 0)
            continue;
        /* Wait for the first counts callback before baselining, so a flow
         * whose description arrives before its counts is not baselined at
         * rx=tx=0 (which would inject its lifetime bytes in one tick). */
        if (!f->has_counts)
            continue;
        if (!f->baselined) {
            f->base_rx = f->rx;
            f->base_tx = f->tx;
            f->baselined = 1;
            continue;   /* contributes 0 this pass */
        }
        g_copy[ncopy].pid = f->pid;
        g_copy[ncopy].closed_index = -1;
        g_copy[ncopy].rx = f->rx >= f->base_rx ? f->rx - f->base_rx : 0;
        g_copy[ncopy].tx = f->tx >= f->base_tx ? f->tx - f->base_tx : 0;
        ncopy++;
    }
    for (i = 0; i < MAX_CLOSED; i++) {
        if (g_closed[i].pid <= 0)
            continue;
        g_copy[ncopy].pid = g_closed[i].pid;
        g_copy[ncopy].closed_index = (int)i;
        g_copy[ncopy].rx = g_closed[i].rx;
        g_copy[ncopy].tx = g_closed[i].tx;
        ncopy++;
    }
    os_unfair_lock_unlock(&g_lock);

    /* Fold, liveness probes and responsible() mapping run outside the lock. */
    for (i = 0; i < ncopy; i++) {
        if (g_copy[i].closed_index >= 0 && kill(g_copy[i].pid, 0) != 0 && errno == ESRCH) {
            g_dead[ndead++] = g_copy[i];   /* process gone: clear below */
            continue;
        }
        add_to(g_scratch, &npids, MAX_FLOWS, g_copy[i].pid, g_copy[i].rx, g_copy[i].tx);
    }
    if (ndead) {
        os_unfair_lock_lock(&g_lock);
        for (i = 0; i < ndead; i++) {
            ClosedSlot *c = &g_closed[g_dead[i].closed_index];
            /* A removed-block folding that lands here just after the pid
             * died can be wiped by this clear; acceptable since the
             * process is already gone and its bytes no longer matter. */
            if (c->pid == g_dead[i].pid)   /* slot not reused meanwhile */
                memset(c, 0, sizeof(*c));
        }
        os_unfair_lock_unlock(&g_lock);
    }

    for (i = 0; i < npids; i++) {
        int32_t key = g_scratch[i].key_pid;
        if (g_api.responsible) {
            pid_t r = g_api.responsible(key);
            if (r > 0)
                key = r;
        }
        add_to(out, &napps, capacity, key, g_scratch[i].rx_bytes, g_scratch[i].tx_bytes);
    }
    return (long)napps;
}

static const PulseNetAppSource g_source = { netapps_list, netapps_monotonic_ns, NULL };

const PulseNetAppSource *pulse_netapps_source(void)
{
    return &g_source;
}

int pulse_netapps_start(void)
{
    NStatManagerRef mgr;
    unsigned session;

    os_unfair_lock_lock(&g_lock);
    mgr = g_mgr;
    session = g_session;
    os_unfair_lock_unlock(&g_lock);
    if (mgr)
        return 1;
    if (!resolve_api())
        return 0;
    if (!g_queue || !g_query_done) {
        /* Create only what is missing, so a partial failure is retried and
         * never leaves g_queue set with g_query_done NULL. */
        if (!g_query_done)
            g_query_done = dispatch_semaphore_create(0);
        if (!g_query_done)
            return 0;
        if (!g_queue) {
            dispatch_queue_attr_t attr = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0);
            g_queue = dispatch_queue_create("com.tmt.utilities.pulse.netapps", attr);
        }
        if (!g_queue)
            return 0;
    }
    mgr = g_api.create(kCFAllocatorDefault, g_queue, ^(NStatSourceRef src, void *unused) {
        (void)unused;
        on_source_added(src, session);
    });
    if (!mgr)
        return 0;
    os_unfair_lock_lock(&g_lock);
    g_mgr = mgr;
    os_unfair_lock_unlock(&g_lock);
    g_api.add_tcp(mgr);
    g_api.add_udp(mgr);
    return 1;
}

static void destroy_on_queue(void *context)
{
    g_api.destroy((NStatManagerRef)context);
}

void pulse_netapps_stop(void)
{
    NStatManagerRef mgr;

    os_unfair_lock_lock(&g_lock);
    mgr = g_mgr;
    g_mgr = NULL;
    g_session++;   /* blocks of the old session become no-ops */
    os_unfair_lock_unlock(&g_lock);
    if (!mgr)
        return;
    dispatch_sync_f(g_queue, mgr, destroy_on_queue);

    os_unfair_lock_lock(&g_lock);
    memset(g_flows, 0, sizeof(g_flows));
    memset(g_closed, 0, sizeof(g_closed));
    os_unfair_lock_unlock(&g_lock);
}
