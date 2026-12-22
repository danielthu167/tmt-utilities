// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - text formatting. No dynamic allocation; callers own buffers.
 */
#ifndef TMT_PULSE_FORMAT_H
#define TMT_PULSE_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* "0 B/s", "980 B/s", "1.2 KB/s", "13 KB/s", "1.4 MB/s", "1.1 GB/s".
 * Units are binary (1 KB = 1024 B), like Activity Monitor's network tab. */
void format_transfer_rate(double bytes_per_second, char *buffer, size_t buffer_size);

/* "0 B", "512 KB", "1.5 GB", "16 GB". 1024-based, same rounding rules as
 * format_transfer_rate (promotion at >= 999.5, no pointless trailing ".0"). */
void format_bytes(uint64_t bytes, char *buffer, size_t buffer_size);

/* "46%" (rounded, clamped to 0..100). */
void format_percent(double percent, char *buffer, size_t buffer_size);

/* "60°" or "--°" when unavailable. UTF-8 output. */
void format_temperature(double celsius, int available, char *buffer, size_t buffer_size);

/* ISO 3166-1 alpha-2 code (either case) -> UTF-8 flag emoji (two regional
 * indicator symbols, 8 bytes). Invalid input or buffer_size < 9 -> "". */
void format_country_flag(const char *country_code, char *buffer, size_t buffer_size);

#ifdef __cplusplus
}
#endif

#endif
