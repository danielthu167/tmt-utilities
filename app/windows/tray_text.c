// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "tray_text.h"

#include <stdio.h>
#include <string.h>

size_t pulse_utf8_truncate(char *s, size_t max_bytes)
{
    size_t len = strlen(s);

    if (len <= max_bytes)
        return len;
    len = max_bytes;
    /* Step back over continuation bytes (10xxxxxx) to a lead byte, then drop it. */
    while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80)
        len--;
    s[len] = '\0';
    return len;
}

void pulse_tray_tooltip(const PulseTrayText *t, char *out, size_t out_size)
{
    char buf[256];
    size_t n = 0;

    buf[0] = '\0';
    if (t->show_cpu)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s %s", t->cpu_label, t->cpu);
    if (t->show_memory && n < sizeof(buf))
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s%s %s",
                              n ? " | " : "", t->memory_label, t->memory);
    if (t->show_temperature && t->temperature && n < sizeof(buf))
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "%s%s", n ? " | " : "", t->temperature);
    if (t->show_network && n < sizeof(buf))
        snprintf(buf + n, sizeof(buf) - n, "%s\xE2\x86\x91%s \xE2\x86\x93%s",
                 n ? "\n" : "", t->upload, t->download);

    if (out_size == 0)
        return;
    pulse_utf8_truncate(buf, out_size - 1);
    memcpy(out, buf, strlen(buf) + 1);
}
