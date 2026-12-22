// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_timer.h"
#include "test_util.h"

#define DAY 20260929u
#define MIN_MS 60000u

static BreakTimer t;
static uint64_t awake = 1000, cont = 1000;

static unsigned tick(uint64_t ms, uint64_t idle, unsigned hold, uint32_t day)
{
    awake += ms;
    cont += ms;
    return break_timer_tick(&t, awake, cont, idle, hold, day);
}

/* Sleep, then 5 s awake. */
static unsigned nap(uint64_t slept, uint64_t idle, uint32_t day)
{
    cont += slept;
    return tick(5000, idle, 0, day);
}

static void work(uint64_t ms)
{
    for (uint64_t d = 0; d < ms; d += 5000)
        tick(5000, 1000, 0, DAY);
}

static void start(void)
{
    BreakConfig c;
    break_config_default(&c);
    break_timer_init(&t, &c);
    break_timer_tick(&t, awake, cont, 0, 0, DAY);
}

/* n work ticks of 5 s with the given hold bits; returns the OR of their events. */
static unsigned ticks(unsigned n, unsigned hold)
{
    unsigned ev = 0;
    for (unsigned i = 0; i < n; i++)
        ev |= tick(5000, 1000, hold, DAY);
    return ev;
}

/* Start, work up to due, then n ticks in DUE. */
static void due_for(unsigned n)
{
    start();
    work(50u * MIN_MS);
    CHECK(t.phase == BREAK_DUE);
    ticks(n, 0);
}

static void test_due_and_tiers(void)
{
    start();
    work(50u * MIN_MS - 5000u);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(break_timer_until_due_ms(&t) == 5000u);
    unsigned ev = tick(5000, 1000, 0, DAY);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_DUE);
    CHECK(t.tier == BREAK_TIER_TINT);
    CHECK(break_timer_until_due_ms(&t) == 0);

    ev = ticks(23, 0);
    CHECK(ev == 0);
    CHECK(t.tier == BREAK_TIER_TINT);
    ev = tick(5000, 1000, 0, DAY); /* tick 24: due 2 min */
    CHECK(ev == BREAK_EV_TIER);
    CHECK(t.tier == BREAK_TIER_BANNER);
    ev = ticks(35, 0);
    CHECK(ev == 0);
    ev = tick(5000, 1000, 0, DAY); /* tick 60: due 5 min */
    CHECK(ev == BREAK_EV_TIER);
    CHECK(t.tier == BREAK_TIER_OVERLAY);
    CHECK(break_timer_needs_hold(&t, 1000) == 1);
}

static void test_hold_at_overlay(void)
{
    due_for(60);
    CHECK(t.tier == BREAK_TIER_OVERLAY);
    unsigned ev = tick(5000, 1000, BREAK_HOLD_SHARING, DAY);
    CHECK(ev == BREAK_EV_TIER);
    CHECK(t.tier == BREAK_TIER_TINT);
    CHECK(t.hold == BREAK_HOLD_SHARING);
    ticks(120, BREAK_HOLD_SHARING); /* 10 min held */
    CHECK(t.tier == BREAK_TIER_TINT);
    CHECK(t.phase == BREAK_DUE);

    tick(5000, 1000, 0, DAY); /* release: 1 min grace */
    CHECK(t.tier == BREAK_TIER_TINT);
    ticks(11, 0);
    CHECK(t.tier == BREAK_TIER_TINT);
    ev = tick(5000, 1000, 0, DAY); /* 12th tick after the release */
    CHECK(ev == BREAK_EV_TIER);
    CHECK(t.tier == BREAK_TIER_BANNER);
    ticks(35, 0);
    CHECK(t.tier == BREAK_TIER_BANNER);
    tick(5000, 1000, 0, DAY);
    CHECK(t.tier == BREAK_TIER_OVERLAY);
}

static void test_hold_before_banner(void)
{
    due_for(6); /* due 30 s */
    ticks(12, BREAK_HOLD_MEETING);
    CHECK(t.tier == BREAK_TIER_TINT);
    tick(5000, 1000, 0, DAY); /* release */
    ticks(12, 0);             /* grace */
    CHECK(t.tier == BREAK_TIER_TINT);
    ticks(17, 0);
    CHECK(t.tier == BREAK_TIER_TINT);
    tick(5000, 1000, 0, DAY); /* due 30 s + 90 s = 2 min */
    CHECK(t.tier == BREAK_TIER_BANNER);
}

static void test_config_change(void)
{
    BreakConfig c;
    start();
    work(30u * MIN_MS);
    CHECK(t.phase == BREAK_WORKING);
    break_config_default(&c);
    c.work_ms = 25u * MIN_MS;
    unsigned ev = break_timer_set_config(&t, &c);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_DUE);
    CHECK(t.tier == BREAK_TIER_TINT);

    c.work_ms = 60u * MIN_MS;
    ev = break_timer_set_config(&t, &c);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.tier == BREAK_TIER_NONE);
    CHECK(break_timer_until_due_ms(&t) == 30u * MIN_MS);
}

static void test_walk_away_at_banner(void)
{
    due_for(24);
    CHECK(t.tier == BREAK_TIER_BANNER);
    uint32_t breaks = t.breaks;
    unsigned ev = 0;
    for (uint64_t idle = 6000; idle < 300000u + 5000u; idle += 5000)
        ev = tick(5000, idle, 0, DAY);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER | BREAK_EV_BREAK));
    CHECK(t.phase == BREAK_AWAY);
    CHECK(t.tier == BREAK_TIER_NONE);
    CHECK(t.breaks == breaks + 1);
}

static void test_snooze(void)
{
    start();
    work(MIN_MS);
    CHECK(break_timer_snooze(&t) == 0);
    CHECK(t.phase == BREAK_WORKING);

    due_for(24);
    CHECK(t.tier == BREAK_TIER_BANNER);
    unsigned ev = break_timer_snooze(&t);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_SNOOZED);
    CHECK(t.tier == BREAK_TIER_NONE);
    CHECK(break_timer_until_due_ms(&t) == 300000u);
    CHECK(break_timer_needs_hold(&t, 1000) == 1);
    uint64_t streak = t.streak_ms;
    ev = ticks(59, 0);
    CHECK(ev == 0);
    CHECK(t.phase == BREAK_SNOOZED);
    CHECK(t.streak_ms == streak + 59u * 5000u);
    ev = tick(5000, 1000, 0, DAY); /* the snooze ends: straight to the banner */
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_DUE);
    CHECK(t.tier == BREAK_TIER_BANNER);
    ticks(35, 0);
    CHECK(t.tier == BREAK_TIER_BANNER);
    tick(5000, 1000, 0, DAY); /* 3 min later */
    CHECK(t.tier == BREAK_TIER_OVERLAY);

    /* The snooze ends during a call: tint until it ends, then grace, then the banner. */
    due_for(24);
    break_timer_snooze(&t);
    ticks(59, BREAK_HOLD_MEETING);
    tick(5000, 1000, BREAK_HOLD_MEETING, DAY);
    CHECK(t.phase == BREAK_DUE);
    CHECK(t.tier == BREAK_TIER_TINT);
    ticks(10, BREAK_HOLD_MEETING);
    CHECK(t.tier == BREAK_TIER_TINT);
    tick(5000, 1000, 0, DAY); /* release */
    ticks(11, 0);
    CHECK(t.tier == BREAK_TIER_TINT);
    tick(5000, 1000, 0, DAY);
    CHECK(t.tier == BREAK_TIER_BANNER);
}

static void test_skip(void)
{
    due_for(60);
    CHECK(t.tier == BREAK_TIER_OVERLAY);
    uint32_t breaks = t.breaks;
    unsigned ev = break_timer_skip(&t);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);
    CHECK(t.tier == BREAK_TIER_NONE);
    CHECK(t.breaks == breaks);
    CHECK(break_timer_skip(&t) == 0);
    work(50u * MIN_MS - 5000u);
    CHECK(t.phase == BREAK_WORKING);
    tick(5000, 1000, 0, DAY);
    CHECK(t.phase == BREAK_DUE);

    /* Skip also ends a snooze. */
    break_timer_snooze(&t);
    CHECK(break_timer_skip(&t) == BREAK_EV_PHASE);
    CHECK(t.phase == BREAK_WORKING);
}

static void test_break_session(void)
{
    start();
    work(10u * MIN_MS);
    uint32_t breaks = t.breaks;
    uint64_t worked = t.worked_ms;
    unsigned ev = break_timer_start_break(&t);
    CHECK(ev == BREAK_EV_PHASE);
    CHECK(t.phase == BREAK_ON_BREAK);
    CHECK(t.tier == BREAK_TIER_NONE);
    CHECK(t.break_left_ms == 300000u);
    CHECK(t.break_len_ms == 300000u);
    CHECK(break_timer_start_break(&t) == 0);
    CHECK(break_timer_needs_hold(&t, 10u * MIN_MS) == 0);
    for (unsigned i = 0; i < 59; i++) {
        ev = tick(5000, 10u * MIN_MS, BREAK_HOLD_MEETING, DAY);
        CHECK(ev == 0);
    }
    CHECK(t.phase == BREAK_ON_BREAK);
    CHECK(t.break_left_ms == 5000u);
    CHECK(t.worked_ms == worked);
    CHECK(t.breaks == breaks);
    ev = tick(5000, 10u * MIN_MS, BREAK_HOLD_MEETING, DAY);
    CHECK(ev == (BREAK_EV_BREAK | BREAK_EV_PHASE));
    CHECK(t.breaks == breaks + 1);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);
    CHECK(t.worked_ms == worked);

    /* Ended early: 30 s does not count, 60 s does. */
    work(10u * MIN_MS);
    breaks = t.breaks;
    break_timer_start_break(&t);
    ticks(6, 0);
    ev = break_timer_end_break(&t);
    CHECK(ev == BREAK_EV_PHASE);
    CHECK(t.breaks == breaks);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);
    CHECK(break_timer_end_break(&t) == 0);

    work(10u * MIN_MS);
    break_timer_start_break(&t);
    ticks(12, 0);
    ev = break_timer_end_break(&t);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_BREAK));
    CHECK(t.breaks == breaks + 1);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);

    /* Taken from the overlay. */
    due_for(60);
    ev = break_timer_start_break(&t);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_TIER));
    CHECK(t.phase == BREAK_ON_BREAK);
    CHECK(t.tier == BREAK_TIER_NONE);
}

static void test_break_sleep_and_config(void)
{
    start();
    work(10u * MIN_MS);
    uint32_t breaks = t.breaks;
    break_timer_start_break(&t);
    ticks(12, 0);
    unsigned ev = nap(10u * MIN_MS, 500, DAY);
    CHECK(ev & BREAK_EV_BREAK);
    CHECK(t.breaks == breaks + 1);
    CHECK(t.phase == BREAK_WORKING);

    BreakConfig c;
    break_config_default(&c);
    break_timer_start_break(&t);
    ticks(2, 0);
    c.break_ms = 10u * MIN_MS;
    break_timer_set_config(&t, &c);
    CHECK(t.phase == BREAK_ON_BREAK);
    CHECK(t.break_len_ms == 300000u);
    CHECK(t.break_left_ms == 290000u);
    CHECK(t.cfg.break_ms == 10u * MIN_MS);
}

int main(void)
{
    test_due_and_tiers();
    test_hold_at_overlay();
    test_hold_before_banner();
    test_config_change();
    test_walk_away_at_banner();
    test_snooze();
    test_skip();
    test_break_session();
    test_break_sleep_and_config();
    return TEST_RESULT();
}
