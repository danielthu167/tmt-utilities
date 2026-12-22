// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_format.h"

#include <stdio.h>

ClipAgeUnit clip_format_age(int64_t created_unix, int64_t now_unix, uint32_t *value)
{
    int64_t age = now_unix > created_unix ? now_unix - created_unix : 0;
    ClipAgeUnit unit = CLIP_AGE_NOW;
    int64_t count = 0;

    if (age >= 24 * 3600) {
        unit = CLIP_AGE_DAYS;
        count = age / (24 * 3600);
    } else if (age >= 3600) {
        unit = CLIP_AGE_HOURS;
        count = age / 3600;
    } else if (age >= 60) {
        unit = CLIP_AGE_MINUTES;
        count = age / 60;
    }
    if (value)
        *value = count > 0xffffffffll ? 0xffffffffu : (uint32_t)count;
    return unit;
}

size_t clip_format_bytes(uint64_t bytes, char *buf, size_t size)
{
    static const char *const units[] = { "KB", "MB", "GB" };
    uint64_t whole = bytes, rest = 0;
    int unit = -1, n;

    while (whole >= 1024u && unit < 2) {
        rest = whole % 1024u;
        whole /= 1024u;
        unit++;
    }
    if (unit < 0)
        n = snprintf(buf, size, "%llu B", (unsigned long long)whole);
    else if (whole < 10u)
        n = snprintf(buf, size, "%llu.%llu %s", (unsigned long long)whole,
                     (unsigned long long)(rest * 10u / 1024u), units[unit]);
    else
        n = snprintf(buf, size, "%llu %s", (unsigned long long)whole, units[unit]);
    if (n <= 0 || (size_t)n >= size) {
        if (size > 0)
            buf[0] = '\0';
        return 0;
    }
    return (size_t)n;
}
