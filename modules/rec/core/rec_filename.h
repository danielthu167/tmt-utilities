// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Recording filenames: "<prefix> YYYY-MM-DD <joiner> HH.MM.SS.<ext>", with
 * " (n)" before the extension when n > 1. prefix/joiner are localized by the
 * UI layer; ext is "mov" or "mp4". Names never contain '/' (path safety).
 */
#ifndef TMT_REC_FILENAME_H
#define TMT_REC_FILENAME_H

#include <stddef.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0 on success; -1 on a bad argument, a '/' in prefix/joiner, an ext that is
 * not 1-8 ASCII alphanumerics, or buf too small (buf is then ""). */
int rec_format_filename(const struct tm *t, const char *prefix, const char *joiner,
                        unsigned n, const char *ext, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
