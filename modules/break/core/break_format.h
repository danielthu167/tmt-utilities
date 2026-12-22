// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Locale-neutral time values for the break UI; labels and units come from the UI layer. */
#ifndef TMT_BREAK_FORMAT_H
#define TMT_BREAK_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Countdown text "MM:SS", or "H:MM:SS" from one hour; rounds up to whole seconds so it never
 * shows 00:00 before the end. 0 on success; -1 when buf is too small (buf is then ""). */
int break_format_clock(uint64_t ms, char *buf, size_t size);

/* Whole hours and minutes of ms for the UI's localized "%ld min" / "%ld h %ld min";
 * round_up = 1 for time left (never 0 before the end), 0 for time spent. */
void break_split_minutes(uint64_t ms, int round_up, unsigned *hours, unsigned *minutes);

#ifdef __cplusplus
}
#endif

#endif
