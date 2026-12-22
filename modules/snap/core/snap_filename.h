// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Screenshot filenames: "<prefix> YYYY-MM-DD <joiner> HH.MM.SS.png", with
 * " (n)" before ".png" when n > 1. prefix and joiner are localized by the UI
 * layer; core only formats numbers.
 */
#ifndef TMT_SNAP_FILENAME_H
#define TMT_SNAP_FILENAME_H

#include <stddef.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0 on success; -1 when buf is too small (buf is then ""). */
int snap_format_filename(const struct tm *t, const char *prefix, const char *joiner,
                         unsigned n, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
