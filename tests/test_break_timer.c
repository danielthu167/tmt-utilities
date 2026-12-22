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

/* Idle grows 5 s per tick from the last input until it reaches `until`; hold is passed only
 * when the timer asks for it. Returns the events of the last tick. */
static unsigned idle_ramp(uint64_t until, unsigned hold)
{
    unsigned ev = 0;
    for (uint64_t idle = 6000; idle <= until + 4999; idle += 5000)
        ev = tick(5000, idle, break_timer_needs_hold(&t, idle) ? hold : 0, DAY);
    return ev;
}

static void test_config(void)
{
    BreakConfig c;
    break_config_default(&c);
    CHECK(c.work_ms == 50u * MIN_MS);
    CHECK(c.break_ms == 5u * MIN_MS);
    CHECK(c.idle_ms == 5u * MIN_MS);

    c.work_ms = 0;
    c.break_ms = 0;
    c.idle_ms = 0;
    break_timer_init(&t, &c);
    CHECK(t.cfg.work_ms == MIN_MS);
    CHECK(t.cfg.break_ms == MIN_MS);
    CHECK(t.cfg.idle_ms == MIN_MS);

    c.work_ms = 500u * MIN_MS;
    c.break_ms = 45u * MIN_MS;
    c.idle_ms = 90u * MIN_MS;
    break_timer_init(&t, &c);
    CHECK(t.cfg.work_ms == 180u * MIN_MS);
    CHECK(t.cfg.break_ms == 30u * MIN_MS);
    CHECK(t.cfg.idle_ms == 60u * MIN_MS);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.tier == BREAK_TIER_NONE);
}

static void test_active_time(void)
{
    start();
    CHECK(t.day == DAY);
    CHECK(t.worked_ms == 0);
    CHECK(t.streak_ms == 0);

    work(10u * MIN_MS);
    CHECK(t.streak_ms == 600000u);
    CHECK(t.worked_ms == 600000u);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.tier == BREAK_TIER_NONE);

    CHECK(break_timer_needs_hold(&t, 1000) == 0);
    CHECK(break_timer_needs_hold(&t, 300000) == 1);
}

static void test_natural_break(void)
{
    start();
    work(10u * MIN_MS);
    unsigned ev = 0;
    for (unsigned k = 1; k <= 59; k++)
        ev = tick(5000, 1000 + 5000u * k, 0, DAY);
    CHECK(ev == 0);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.worked_ms == 895000u);

    ev = tick(5000, 301000, 0, DAY);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_BREAK));
    CHECK(t.phase == BREAK_AWAY);
    CHECK(t.breaks == 1);
    CHECK(t.worked_ms == 599000u);

    /* Nothing counts while away. */
    tick(5000, 306000, 0, DAY);
    CHECK(t.worked_ms == 599000u);

    ev = tick(5000, 2000, 0, DAY);
    CHECK(ev == BREAK_EV_PHASE);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);

    /* Too short to count. */
    work(30000);
    ev = idle_ramp(300000, 0);
    CHECK(ev == BREAK_EV_PHASE);
    CHECK(t.phase == BREAK_AWAY);
    CHECK(t.breaks == 1);
    tick(5000, 2000, 0, DAY);
    CHECK(t.phase == BREAK_WORKING);

    /* A call is not a break. */
    work(10u * MIN_MS);
    idle_ramp(296000, BREAK_HOLD_MEETING);
    uint64_t worked = t.worked_ms, streak = t.streak_ms;
    uint64_t idle = 301000;
    for (unsigned i = 0; i < 20; i++, idle += 5000) {
        CHECK(break_timer_needs_hold(&t, idle) == 1);
        tick(5000, idle, BREAK_HOLD_MEETING, DAY);
        CHECK(t.phase == BREAK_WORKING);
        CHECK(t.hold == BREAK_HOLD_MEETING);
    }
    CHECK(t.worked_ms == worked + 20u * 5000u);
    CHECK(t.streak_ms == streak + 20u * 5000u);
    worked = t.worked_ms;
    ev = tick(5000, idle, 0, DAY);
    CHECK(ev == (BREAK_EV_PHASE | BREAK_EV_BREAK));
    CHECK(t.phase == BREAK_AWAY);
    CHECK(t.worked_ms == worked);
    CHECK(t.breaks == 2);
    CHECK(t.hold == 0);
}

static void test_day(void)
{
    start();
    work(10u * MIN_MS);
    unsigned ev = tick(5000, 1000, 0, DAY + 1);
    CHECK(ev & BREAK_EV_DAY);
    CHECK(t.day == DAY + 1);
    /* The day resets before the tick's awake time is counted: its 5 s belong to the new day. */
    CHECK(t.worked_ms == 5000u);
    CHECK(t.breaks == 0);
    CHECK(t.streak_ms == 605000u);
}

static void test_clock_backwards(void)
{
    start();
    work(MIN_MS);
    uint64_t worked = t.worked_ms;
    awake -= 30000;
    cont -= 30000;
    unsigned ev = break_timer_tick(&t, awake, cont, 1000, 0, DAY);
    CHECK(ev == 0);
    CHECK(t.worked_ms == worked);
    CHECK(t.phase == BREAK_WORKING);
    tick(5000, 1000, 0, DAY);
    CHECK(t.worked_ms == worked + 5000u);
}

static void test_sleep(void)
{
    /* Long sleep: a break, and the wake input starts a new streak. */
    start();
    work(10u * MIN_MS);
    uint32_t breaks = t.breaks;
    unsigned ev = nap(10u * MIN_MS, 500, DAY);
    CHECK(ev & BREAK_EV_BREAK);
    CHECK(t.breaks == breaks + 1);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(t.streak_ms == 0);
    CHECK(t.worked_ms == 599000u);

    /* Idle, then a short sleep: together they make a break. */
    start();
    work(10u * MIN_MS);
    breaks = t.breaks;
    idle_ramp(181000, 0);
    CHECK(t.phase == BREAK_WORKING);
    ev = nap(2u * MIN_MS, 500, DAY);
    CHECK(ev & BREAK_EV_BREAK);
    CHECK(t.breaks == breaks + 1);

    /* A short sleep right after input: neither work nor a break. */
    start();
    work(10u * MIN_MS);
    breaks = t.breaks;
    ev = nap(2u * MIN_MS, 500, DAY);
    CHECK((ev & BREAK_EV_BREAK) == 0);
    CHECK(t.breaks == breaks);
    CHECK(t.worked_ms == 605000u);
    CHECK(t.streak_ms == 605000u);

    /* Overnight: the break lands on the old day, then the day resets. */
    start();
    work(10u * MIN_MS);
    ev = nap(8u * 60u * MIN_MS, 500, DAY + 1);
    CHECK((ev & (BREAK_EV_DAY | BREAK_EV_BREAK)) == (BREAK_EV_DAY | BREAK_EV_BREAK));
    CHECK(t.day == DAY + 1);
    CHECK(t.breaks == 0);
    CHECK(t.worked_ms == 0);
    CHECK(t.phase == BREAK_WORKING);
}

int main(void)
{
    test_config();
    test_active_time();
    test_natural_break();
    test_day();
    test_clock_backwards();
    test_sleep();
    return TEST_RESULT();
}
