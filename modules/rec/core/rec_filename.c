// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_filename.h"

#include <stdio.h>
#include <string.h>

static int ext_ok(const char *ext)
{
    size_t len = strlen(ext);
    if (len == 0 || len > 8)
        return 0;
    for (size_t i = 0; i < len; i++) {
        char c = ext[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return 0;
    }
    return 1;
}

int rec_format_filename(const struct tm *t, const char *prefix, const char *joiner,
                        unsigned n, const char *ext, char *buf, size_t size)
{
    int written;
    if (!buf || size == 0)
        return -1;
    buf[0] = '\0';
    if (!t || !prefix || !joiner || !ext || !ext_ok(ext) || strchr(prefix, '/') || strchr(joiner, '/'))
        return -1;
    if (n > 1)
        written = snprintf(buf, size, "%s %04d-%02d-%02d %s %02d.%02d.%02d (%u).%s", prefix,
                           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, joiner,
                           t->tm_hour, t->tm_min, t->tm_sec, n, ext);
    else
        written = snprintf(buf, size, "%s %04d-%02d-%02d %s %02d.%02d.%02d.%s", prefix,
                           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, joiner,
                           t->tm_hour, t->tm_min, t->tm_sec, ext);
    if (written < 0 || (size_t)written >= size) {
        /* Never hand back a name cut mid UTF-8 sequence. */
        buf[0] = '\0';
        return -1;
    }
    return 0;
}
