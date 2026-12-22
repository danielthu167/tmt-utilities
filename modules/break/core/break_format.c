// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_format.h"

#include <stdio.h>

int break_format_clock(uint64_t ms, char *buf, size_t size)
{
    int written;
    uint64_t total, h, m, s;
    if (!buf || size == 0)
        return -1;
    total = (ms + 999u) / 1000u;
    h = total / 3600u;
    m = (total / 60u) % 60u;
    s = total % 60u;
    if (h > 0)
        written = snprintf(buf, size, "%u:%02u:%02u", (unsigned)h, (unsigned)m, (unsigned)s);
    else
        written = snprintf(buf, size, "%02u:%02u", (unsigned)m, (unsigned)s);
    if (written < 0 || (size_t)written >= size) {
        buf[0] = '\0';
        return -1;
    }
    return 0;
}

void break_split_minutes(uint64_t ms, int round_up, unsigned *hours, unsigned *minutes)
{
    uint64_t total = round_up ? (ms + 59999u) / 60000u : ms / 60000u;
    if (hours)
        *hours = (unsigned)(total / 60u);
    if (minutes)
        *minutes = (unsigned)(total % 60u);
}
