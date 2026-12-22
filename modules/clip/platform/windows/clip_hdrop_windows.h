// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * CF_HDROP payloads (DROPFILES + UTF-16 file list) <-> UTF-8 lines, one path per line.
 * Portable C99 with no Win32 types, so a test runs on every OS.
 */
#ifndef TMT_CLIP_HDROP_WINDOWS_H
#define TMT_CLIP_HDROP_WINDOWS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CLIP_HDROP_HEADER_SIZE 20u

/* Builds a wide DROPFILES block from newline-separated UTF-8 paths (empty lines skipped).
 * Returns the block size, or 0 when there is no path, the text is not valid UTF-8 or
 * cap is too small. Never needs more than CLIP_HDROP_HEADER_SIZE + 2 * len + 4 bytes. */
size_t clip_hdrop_build(const char *lines, size_t len, unsigned char *out, size_t cap);

/* Parses a wide DROPFILES block into newline-separated UTF-8 paths (no trailing newline,
 * NUL-terminated). Returns the text length and the path count in *count, or 0 for a
 * malformed or ANSI block, or when out (cap bytes incl. NUL) is too small. */
size_t clip_hdrop_parse(const unsigned char *buf, size_t len, char *out, size_t cap, uint32_t *count);

#ifdef __cplusplus
}
#endif

#endif
