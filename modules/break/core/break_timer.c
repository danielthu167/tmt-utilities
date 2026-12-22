// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_timer.h"

#include <string.h>

static uint32_t clamp_minutes(uint32_t ms, uint32_t lo_min, uint32_t hi_min)
{
    uint32_t lo = lo_min * BREAK_MINUTE_MS, hi = hi_min * BREAK_MINUTE_MS;
    return ms < lo ? lo : (ms > hi ? hi : ms);
}

static BreakConfig clamp_config(const BreakConfig *c)
{
    BreakConfig out;
    break_config_default(&out);
    if (c)
        out = *c;
    out.work_ms = clamp_minutes(out.work_ms, 1, 180);
    out.break_ms = clamp_minutes(out.break_ms, 1, 30);
    out.idle_ms = clamp_minutes(out.idle_ms, 1, 60);
    return out;
}

static BreakTier tier_of(const BreakTimer *t)
{
    if (t->phase != BREAK_DUE)
        return BREAK_TIER_NONE;
    if (t->held || t->grace_ms > 0)
        return BREAK_TIER_TINT;
    if (t->due_ms >= BREAK_OVERLAY_AFTER_MS)
        return BREAK_TIER_OVERLAY;
    if (t->due_ms >= BREAK_BANNER_AFTER_MS)
        return BREAK_TIER_BANNER;
    return BREAK_TIER_TINT;
}

/* Phase/tier events against the state before a change. */
static unsigned finish(BreakTimer *t, BreakPhase phase0, BreakTier tier0, unsigned ev)
{
    t->tier = tier_of(t);
    if (t->tier != tier0)
        ev |= BREAK_EV_TIER;
    if (t->phase != phase0)
        ev |= BREAK_EV_PHASE;
    return ev;
}

static void clear_nudge(BreakTimer *t)
{
    t->due_ms = 0;
    t->grace_ms = 0;
    t->snooze_ms = 0;
    t->held = 0;
}

/* R8: the nudge starts at the tint; R9 runs from the next tick. */
static void become_due(BreakTimer *t)
{
    t->phase = BREAK_DUE;
    clear_nudge(t);
}

/* R4 */
static unsigned natural_break(BreakTimer *t)
{
    unsigned ev = 0;
    uint64_t credit = t->idle_credit_ms;
    t->worked_ms -= credit < t->worked_ms ? credit : t->worked_ms;
    if (t->streak_ms >= credit + BREAK_MIN_COUNTED_MS) {
        t->breaks++;
        ev |= BREAK_EV_BREAK;
    }
    t->phase = BREAK_AWAY;
    t->streak_ms = 0;
    t->idle_credit_ms = 0;
    clear_nudge(t);
    return ev;
}

/* Back to work after a break: a new streak. */
static void back_to_work(BreakTimer *t)
{
    t->phase = BREAK_WORKING;
    t->streak_ms = 0;
    t->idle_credit_ms = 0;
    t->break_left_ms = 0;
    clear_nudge(t);
}

/* R11: runs the break countdown; counts the break when it reaches 0. */
static unsigned run_break(BreakTimer *t, uint64_t ms)
{
    t->break_left_ms -= ms < t->break_left_ms ? ms : t->break_left_ms;
    if (t->break_left_ms > 0)
        return 0;
    t->breaks++;
    back_to_work(t);
    return BREAK_EV_BREAK;
}

void break_config_default(BreakConfig *c)
{
    if (!c)
        return;
    c->work_ms = 50u * BREAK_MINUTE_MS;
    c->break_ms = 5u * BREAK_MINUTE_MS;
    c->idle_ms = 5u * BREAK_MINUTE_MS;
}

void break_timer_init(BreakTimer *t, const BreakConfig *c)
{
    if (!t)
        return;
    memset(t, 0, sizeof(*t));
    t->cfg = clamp_config(c);
    t->phase = BREAK_WORKING;
    t->tier = BREAK_TIER_NONE;
}

unsigned break_timer_set_config(BreakTimer *t, const BreakConfig *c)
{
    BreakPhase phase0;
    BreakTier tier0;
    if (!t)
        return 0;
    phase0 = t->phase;
    tier0 = t->tier;
    t->cfg = clamp_config(c);
    if (t->phase == BREAK_WORKING && t->streak_ms >= t->cfg.work_ms) {
        become_due(t);
    } else if (t->phase == BREAK_DUE && t->streak_ms < t->cfg.work_ms) {
        t->phase = BREAK_WORKING;
        clear_nudge(t);
    }
    return finish(t, phase0, tier0, 0);
}

int break_timer_needs_hold(const BreakTimer *t, uint64_t idle_ms)
{
    if (!t)
        return 0;
    if (t->phase == BREAK_DUE || t->phase == BREAK_SNOOZED)
        return 1;
    return t->phase == BREAK_WORKING && idle_ms >= t->cfg.idle_ms;
}

/* R3–R5 for the awake part of a tick. */
static unsigned run_awake(BreakTimer *t, uint64_t dt, uint64_t idle_ms, unsigned hold)
{
    switch (t->phase) {
    case BREAK_AWAY:
        if (idle_ms < t->cfg.idle_ms) {
            t->phase = BREAK_WORKING;
            t->streak_ms = 0;
            t->idle_credit_ms = 0;
        }
        return 0;
    case BREAK_ON_BREAK:
        return run_break(t, dt);
    default:
        break;
    }
    if (idle_ms >= t->cfg.idle_ms && hold == 0)
        return natural_break(t);
    t->streak_ms += dt;
    t->worked_ms += dt;
    if (hold)
        t->idle_credit_ms = 0;
    else if (idle_ms >= dt)
        t->idle_credit_ms += dt;
    else
        t->idle_credit_ms = idle_ms;

    switch (t->phase) {
    case BREAK_WORKING: /* R8 */
        if (t->streak_ms >= t->cfg.work_ms)
            become_due(t);
        break;
    case BREAK_DUE: /* R9 */
        if (hold) {
            t->held = 1;
        } else if (t->held) {
            t->held = 0;
            t->grace_ms = BREAK_GRACE_MS;
            if (t->due_ms > BREAK_BANNER_AFTER_MS)
                t->due_ms = BREAK_BANNER_AFTER_MS;
        } else if (t->grace_ms > 0) {
            t->grace_ms -= dt < t->grace_ms ? dt : t->grace_ms;
        } else {
            t->due_ms += dt;
        }
        break;
    case BREAK_SNOOZED: /* R10 */
        t->snooze_ms -= dt < t->snooze_ms ? dt : t->snooze_ms;
        if (t->snooze_ms == 0) {
            t->phase = BREAK_DUE;
            t->due_ms = BREAK_BANNER_AFTER_MS;
            t->grace_ms = 0;
            t->held = hold != 0;
        }
        break;
    default:
        break;
    }
    return 0;
}

unsigned break_timer_tick(BreakTimer *t, uint64_t awake_ms, uint64_t continuous_ms,
                          uint64_t idle_ms, unsigned hold, uint32_t day)
{
    BreakPhase phase0;
    BreakTier tier0;
    uint64_t dt, dcont, slept;
    unsigned ev = 0;
    if (!t)
        return 0;
    if (!t->started) {
        t->started = 1;
        t->last_awake_ms = awake_ms;
        t->last_continuous_ms = continuous_ms;
        if (day != 0 && day != t->day) {
            if (t->day != 0) {
                t->worked_ms = 0;
                t->breaks = 0;
                ev |= BREAK_EV_DAY;
            }
            t->day = day;
        }
        return ev;
    }
    phase0 = t->phase;
    tier0 = t->tier;
    /* R1 */
    dt = awake_ms >= t->last_awake_ms ? awake_ms - t->last_awake_ms : 0;
    dcont = continuous_ms >= t->last_continuous_ms ? continuous_ms - t->last_continuous_ms : 0;
    slept = dcont > dt ? dcont - dt : 0;
    t->last_awake_ms = awake_ms;
    t->last_continuous_ms = continuous_ms;
    t->hold = hold;

    /* R6 */
    if (slept > 0) {
        if (t->phase == BREAK_ON_BREAK)
            ev |= run_break(t, slept);
        else if (t->phase != BREAK_AWAY && t->idle_credit_ms + slept >= t->cfg.idle_ms)
            ev |= natural_break(t);
    }

    /* R7 */
    if (day != 0 && day != t->day) {
        t->day = day;
        t->worked_ms = 0;
        t->breaks = 0;
        ev |= BREAK_EV_DAY;
    }
    ev |= run_awake(t, dt, idle_ms, hold);
    return finish(t, phase0, tier0, ev);
}

unsigned break_timer_start_break(BreakTimer *t)
{
    BreakPhase phase0;
    BreakTier tier0;
    if (!t || t->phase == BREAK_ON_BREAK)
        return 0;
    phase0 = t->phase;
    tier0 = t->tier;
    t->phase = BREAK_ON_BREAK;
    /* The streak ends here: a relaunch during the break must not bring it back. */
    t->streak_ms = 0;
    t->idle_credit_ms = 0;
    t->break_left_ms = t->cfg.break_ms;
    t->break_len_ms = t->cfg.break_ms;
    clear_nudge(t);
    return finish(t, phase0, tier0, 0);
}

unsigned break_timer_snooze(BreakTimer *t)
{
    BreakPhase phase0;
    BreakTier tier0;
    if (!t || t->phase != BREAK_DUE)
        return 0;
    phase0 = t->phase;
    tier0 = t->tier;
    t->phase = BREAK_SNOOZED;
    clear_nudge(t);
    t->snooze_ms = BREAK_SNOOZE_MS;
    return finish(t, phase0, tier0, 0);
}

unsigned break_timer_skip(BreakTimer *t)
{
    BreakPhase phase0;
    BreakTier tier0;
    if (!t || (t->phase != BREAK_DUE && t->phase != BREAK_SNOOZED))
        return 0;
    phase0 = t->phase;
    tier0 = t->tier;
    back_to_work(t);
    return finish(t, phase0, tier0, 0);
}

unsigned break_timer_end_break(BreakTimer *t)
{
    BreakPhase phase0;
    BreakTier tier0;
    uint64_t taken, needed;
    unsigned ev = 0;
    if (!t || t->phase != BREAK_ON_BREAK)
        return 0;
    phase0 = t->phase;
    tier0 = t->tier;
    taken = t->break_len_ms - (t->break_left_ms < t->break_len_ms ? t->break_left_ms : t->break_len_ms);
    needed = t->break_len_ms < BREAK_MIN_COUNTED_MS ? t->break_len_ms : BREAK_MIN_COUNTED_MS;
    if (taken >= needed) {
        t->breaks++;
        ev |= BREAK_EV_BREAK;
    }
    back_to_work(t);
    return finish(t, phase0, tier0, ev);
}

uint64_t break_timer_until_due_ms(const BreakTimer *t)
{
    if (!t)
        return 0;
    if (t->phase == BREAK_WORKING)
        return t->streak_ms < t->cfg.work_ms ? t->cfg.work_ms - t->streak_ms : 0;
    if (t->phase == BREAK_SNOOZED)
        return t->snooze_ms;
    return 0;
}
