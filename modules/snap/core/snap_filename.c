// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_filename.h"

#include <stdio.h>

int snap_format_filename(const struct tm *t, const char *prefix, const char *joiner,
                         unsigned n, char *buf, size_t size)
{
    int written;
    if (!buf || size == 0)
        return -1;
    if (!t || !prefix || !joiner) {
        buf[0] = '\0';
        return -1;
    }
    if (n > 1)
        written = snprintf(buf, size, "%s %04d-%02d-%02d %s %02d.%02d.%02d (%u).png", prefix,
                           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, joiner,
                           t->tm_hour, t->tm_min, t->tm_sec, n);
    else
        written = snprintf(buf, size, "%s %04d-%02d-%02d %s %02d.%02d.%02d.png", prefix,
                           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, joiner,
                           t->tm_hour, t->tm_min, t->tm_sec);
    if (written < 0 || (size_t)written >= size) {
        /* Never hand back a name cut mid UTF-8 sequence. */
        buf[0] = '\0';
        return -1;
    }
    return 0;
}
