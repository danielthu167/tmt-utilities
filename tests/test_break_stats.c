// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_stats.h"
#include "test_util.h"

#define DAY 20260929u
#define NOW 1790000000

static BreakTimer fresh(void)
{
    BreakTimer t;
    BreakConfig c;
    break_config_default(&c);
    break_timer_init(&t, &c);
    return t;
}

static void test_format_parse(void)
{
    BreakStats s = {DAY, 3600000u, 3, 1200000u, NOW};
    char buf[128];
    int n = break_stats_format(&s, buf, sizeof(buf));
    CHECK_STR(buf, "break-stats 1 20260929 3600000 3 1200000 1790000000\n");
    CHECK(n == (int)strlen(buf));

    BreakStats back = {0, 0, 0, 0, 0};
    CHECK(break_stats_parse(buf, &back) == 0);
    CHECK(back.day == DAY);
    CHECK(back.worked_ms == 3600000u);
    CHECK(back.breaks == 3);
    CHECK(back.streak_ms == 1200000u);
    CHECK(back.saved_unix == NOW);

    BreakStats keep = {1, 2, 3, 4, 5};
    CHECK(break_stats_parse("", &keep) == -1);
    CHECK(break_stats_parse("break-stats 2 20260929 3600000 3 1200000 1790000000\n", &keep) == -1);
    CHECK(break_stats_parse("break-stats 1 20260929 abc 3 1200000 1790000000\n", &keep) == -1);
    CHECK(break_stats_parse("break-stats 1 20260929 3600000 3 1200000\n", &keep) == -1);
    CHECK(break_stats_parse("break-stats 1 20260929 -5 3 1200000 1790000000\n", &keep) == -1);
    CHECK(break_stats_parse("pulse-stats 1 20260929 3600000 3 1200000 1790000000\n", &keep) == -1);
    CHECK(break_stats_parse(NULL, &keep) == -1);
    CHECK(keep.day == 1 && keep.worked_ms == 2 && keep.breaks == 3 && keep.streak_ms == 4 &&
          keep.saved_unix == 5);

    char small[16] = "x";
    CHECK(break_stats_format(&s, small, sizeof(small)) == -1);
    CHECK(break_stats_format(&s, small, 0) == -1);
}

static void test_snapshot_restore(void)
{
    BreakTimer t = fresh();
    t.day = DAY;
    t.worked_ms = 3600000u;
    t.breaks = 3;
    t.streak_ms = 1200000u;
    BreakStats s;
    break_stats_snapshot(&t, NOW, &s);
    CHECK(s.day == DAY && s.worked_ms == 3600000u && s.breaks == 3 && s.streak_ms == 1200000u &&
          s.saved_unix == NOW);

    /* Relaunch 30 s later: everything back. */
    t = fresh();
    break_stats_restore(&t, &s, DAY, NOW + 30);
    CHECK(t.day == DAY);
    CHECK(t.worked_ms == 3600000u);
    CHECK(t.breaks == 3);
    CHECK(t.streak_ms == 1200000u);
    CHECK(t.phase == BREAK_WORKING);

    /* 10 min later: a break happened meanwhile. */
    t = fresh();
    break_stats_restore(&t, &s, DAY, NOW + 600);
    CHECK(t.worked_ms == 3600000u);
    CHECK(t.breaks == 3);
    CHECK(t.streak_ms == 0);

    /* Another day. */
    t = fresh();
    break_stats_restore(&t, &s, DAY + 1, NOW + 30);
    CHECK(t.day == DAY + 1);
    CHECK(t.worked_ms == 0);
    CHECK(t.breaks == 0);
    CHECK(t.streak_ms == 0);

    /* Wall clock went back. */
    t = fresh();
    break_stats_restore(&t, &s, DAY, NOW - 10);
    CHECK(t.worked_ms == 3600000u);
    CHECK(t.streak_ms == 0);

    /* A restored streak past the interval is due on the next work tick. */
    s.streak_ms = 50u * 60000u;
    t = fresh();
    break_stats_restore(&t, &s, DAY, NOW + 30);
    break_timer_tick(&t, 1000, 1000, 0, 0, DAY);
    break_timer_tick(&t, 6000, 6000, 1000, 0, DAY);
    CHECK(t.phase == BREAK_DUE);
}

/* Quit during a break, relaunch within the idle threshold: the old streak stays gone. */
static void test_restore_after_quit_on_break(void)
{
    BreakTimer t = fresh();
    BreakStats s;
    break_timer_tick(&t, 1000, 1000, 0, 0, DAY);
    break_timer_tick(&t, 1000 + 50u * 60000u, 1000 + 50u * 60000u, 0, 0, DAY);
    CHECK(t.phase == BREAK_DUE);
    CHECK(break_timer_start_break(&t) & BREAK_EV_PHASE);
    CHECK(t.phase == BREAK_ON_BREAK);
    CHECK(t.streak_ms == 0);
    break_stats_snapshot(&t, NOW, &s);
    CHECK(s.streak_ms == 0);

    t = fresh();
    break_stats_restore(&t, &s, DAY, NOW + 30);
    CHECK(t.streak_ms == 0);
    CHECK(t.phase == BREAK_WORKING);
    break_timer_tick(&t, 1000, 1000, 0, 0, DAY);
    break_timer_tick(&t, 6000, 6000, 1000, 0, DAY);
    CHECK(t.phase == BREAK_WORKING);
    CHECK(break_timer_until_due_ms(&t) > 49u * 60000u);
}

int main(void)
{
    test_format_parse();
    test_snapshot_restore();
    test_restore_after_quit_on_break();
    return TEST_RESULT();
}
