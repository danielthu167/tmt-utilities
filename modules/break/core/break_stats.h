// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Today's break totals and the running streak, saved across relaunches as one text line:
 * "break-stats 1 <day> <worked_ms> <breaks> <streak_ms> <saved_unix>\n". */
#ifndef TMT_BREAK_STATS_H
#define TMT_BREAK_STATS_H

#include <stddef.h>
#include <stdint.h>

#include "break_timer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BreakStats {
    uint32_t day;       /* YYYYMMDD of worked/breaks */
    uint64_t worked_ms;
    uint32_t breaks;
    uint64_t streak_ms; /* running streak when saved */
    int64_t saved_unix; /* wall clock of the save */
} BreakStats;

void break_stats_snapshot(const BreakTimer *t, int64_t now_unix, BreakStats *out);
/* Totals come back when s->day == today; the streak too when 0 <= now - saved < idle threshold
 * (a relaunch), else it starts at 0. Leaves the timer WORKING with t->day = today. */
void break_stats_restore(BreakTimer *t, const BreakStats *s, uint32_t today, int64_t now_unix);
/* "break-stats 1 <day> <worked_ms> <breaks> <streak_ms> <saved_unix>\n"; chars written, -1 if
 * it does not fit. */
int break_stats_format(const BreakStats *s, char *buf, size_t size);
/* 0 ok; -1 for anything else (magic, version, missing/non-numeric/negative field); *s untouched. */
int break_stats_parse(const char *text, BreakStats *s);

#ifdef __cplusplus
}
#endif

#endif
