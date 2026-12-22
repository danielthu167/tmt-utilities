// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Tray tooltip text (UTF-8). Portable C with no <windows.h> so it is unit
 * tested on every OS. Labels come from the UI string table; values from
 * the core formatters.
 */
#ifndef TMT_TRAY_TEXT_H
#define TMT_TRAY_TEXT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PULSE_TRAY_TOOLTIP_MAX 128

typedef struct {
    const char *cpu_label;
    const char *cpu;
    const char *memory_label;
    const char *memory;
    const char *upload;
    const char *download;
    int show_cpu;
    int show_memory;
    int show_network;
    const char *temperature;   /* "60°" */
    int show_temperature;      /* 0 also when no reading is available */
} PulseTrayText;

/* "CPU 46% | MEM 58% | 60°\n↑13 KB/s ↓237 KB/s"; hidden parts are omitted. */
void pulse_tray_tooltip(const PulseTrayText *t, char *out, size_t out_size);

/* Cuts s to at most max_bytes without splitting a UTF-8 sequence. */
size_t pulse_utf8_truncate(char *s, size_t max_bytes);

#ifdef __cplusplus
}
#endif

#endif
