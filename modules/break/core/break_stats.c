// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_stats.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BREAK_STATS_MAGIC "break-stats 1 "

void break_stats_snapshot(const BreakTimer *t, int64_t now_unix, BreakStats *out)
{
    if (!t || !out)
        return;
    out->day = t->day;
    out->worked_ms = t->worked_ms;
    out->breaks = t->breaks;
    out->streak_ms = t->streak_ms;
    out->saved_unix = now_unix;
}

void break_stats_restore(BreakTimer *t, const BreakStats *s, uint32_t today, int64_t now_unix)
{
    if (!t)
        return;
    t->phase = BREAK_WORKING;
    t->tier = BREAK_TIER_NONE;
    t->day = today;
    t->worked_ms = 0;
    t->breaks = 0;
    t->streak_ms = 0;
    t->idle_credit_ms = 0;
    if (!s || s->day != today)
        return;
    t->worked_ms = s->worked_ms;
    t->breaks = s->breaks;
    /* gap * 1000 < idle_ms, without overflowing on a wild gap */
    if (s->saved_unix >= 0 && now_unix >= s->saved_unix &&
        (uint64_t)(now_unix - s->saved_unix) < ((uint64_t)t->cfg.idle_ms + 999u) / 1000u)
        t->streak_ms = s->streak_ms;
}

int break_stats_format(const BreakStats *s, char *buf, size_t size)
{
    int n;
    if (!s || !buf || size == 0)
        return -1;
    n = snprintf(buf, size, BREAK_STATS_MAGIC "%" PRIu32 " %" PRIu64 " %" PRIu32 " %" PRIu64
                 " %" PRId64 "\n",
                 s->day, s->worked_ms, s->breaks, s->streak_ms, s->saved_unix);
    if (n < 0 || (size_t)n >= size) {
        buf[0] = '\0';
        return -1;
    }
    return n;
}

/* One unsigned decimal field followed by a space (or, for the last one, end/newline). */
static int parse_field(const char **p, uint64_t max, int last, uint64_t *out)
{
    char *end;
    unsigned long long v;
    if (**p < '0' || **p > '9')
        return -1;
    errno = 0;
    v = strtoull(*p, &end, 10);
    if (errno != 0 || v > max)
        return -1;
    if (last) {
        if (*end == '\n')
            end++;
        if (*end != '\0')
            return -1;
    } else {
        if (*end != ' ')
            return -1;
        end++;
    }
    *p = end;
    *out = (uint64_t)v;
    return 0;
}

int break_stats_parse(const char *text, BreakStats *s)
{
    uint64_t day, worked, breaks, streak, saved;
    const char *p = text;
    if (!text || !s)
        return -1;
    if (strncmp(p, BREAK_STATS_MAGIC, strlen(BREAK_STATS_MAGIC)) != 0)
        return -1;
    p += strlen(BREAK_STATS_MAGIC);
    if (parse_field(&p, UINT32_MAX, 0, &day) != 0 || parse_field(&p, UINT64_MAX, 0, &worked) != 0 ||
        parse_field(&p, UINT32_MAX, 0, &breaks) != 0 ||
        parse_field(&p, UINT64_MAX, 0, &streak) != 0 || parse_field(&p, INT64_MAX, 1, &saved) != 0)
        return -1;
    s->day = (uint32_t)day;
    s->worked_ms = worked;
    s->breaks = (uint32_t)breaks;
    s->streak_ms = streak;
    s->saved_unix = (int64_t)saved;
    return 0;
}
