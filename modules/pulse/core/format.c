// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "format.h"

#include <math.h>
#include <stdio.h>

/* Shared unit-scaling loop: promotes `value` to the largest unit that keeps
 * it below 999.5, then prints with one decimal only where it carries
 * information (below 10, and never a trailing ".0"). Used by both
 * format_transfer_rate and format_bytes. */
static void format_scaled(double value, const char *const *units, size_t unit_count,
                           char *buffer, size_t buffer_size)
{
    size_t unit = 0;

    /* Promote before rounding so 999.7 shows "1.0 KB", not "1000 B". */
    while (value >= 999.5 && unit + 1 < unit_count) {
        value /= 1024.0;
        unit++;
    }

    /* One decimal only where it carries information: below 10 in KB/MB/GB,
     * and never a trailing ".0" ("5 KB", not "5.0 KB"; "1.2 KB" kept). */
    if (unit > 0 && value < 9.95) {
        double tenths = floor(value * 10.0 + 0.5);
        if (fmod(tenths, 10.0) != 0.0) {
            snprintf(buffer, buffer_size, "%.1f %s", tenths / 10.0, units[unit]);
            return;
        }
        value = tenths / 10.0;
    }
    snprintf(buffer, buffer_size, "%.0f %s", value, units[unit]);
}

void format_transfer_rate(double bps, char *buffer, size_t buffer_size)
{
    static const char *const units[] = { "B/s", "KB/s", "MB/s", "GB/s", "TB/s" };
    const size_t unit_count = sizeof(units) / sizeof(units[0]);

    if (!buffer || buffer_size == 0)
        return;

    if (!(bps > 0.0) || isinf(bps))  /* also catches NaN */
        bps = 0.0;

    format_scaled(bps, units, unit_count, buffer, buffer_size);
}

void format_bytes(uint64_t bytes, char *buffer, size_t buffer_size)
{
    static const char *const units[] = { "B", "KB", "MB", "GB", "TB" };
    const size_t unit_count = sizeof(units) / sizeof(units[0]);

    if (!buffer || buffer_size == 0)
        return;

    format_scaled((double)bytes, units, unit_count, buffer, buffer_size);
}

void format_percent(double percent, char *buffer, size_t buffer_size)
{
    if (!buffer || buffer_size == 0)
        return;
    if (!(percent > 0.0))
        percent = 0.0;
    if (percent > 100.0)
        percent = 100.0;
    snprintf(buffer, buffer_size, "%.0f%%", percent);
}

void format_temperature(double celsius, int available, char *buffer, size_t buffer_size)
{
    if (!buffer || buffer_size == 0)
        return;
    if (!available || isnan(celsius) || isinf(celsius))
        snprintf(buffer, buffer_size, "--\xC2\xB0");
    else
        snprintf(buffer, buffer_size, "%.0f\xC2\xB0", celsius);
}

void format_country_flag(const char *country_code, char *buffer, size_t buffer_size)
{
    if (!buffer || buffer_size == 0)
        return;
    buffer[0] = '\0';
    if (!country_code || buffer_size < 9)
        return;
    int index[2];
    for (int i = 0; i < 2; i++) {
        char c = country_code[i];
        if (c >= 'a' && c <= 'z')
            index[i] = c - 'a';
        else if (c >= 'A' && c <= 'Z')
            index[i] = c - 'A';
        else
            return;
    }
    if (country_code[2] != '\0')
        return;
    for (int i = 0; i < 2; i++) {
        /* U+1F1E6 + index = F0 9F 87 (A6 + index) */
        buffer[i * 4 + 0] = '\xF0';
        buffer[i * 4 + 1] = '\x9F';
        buffer[i * 4 + 2] = '\x87';
        buffer[i * 4 + 3] = (char)(0xA6 + index[i]);
    }
    buffer[8] = '\0';
}
