// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Terminals paste the clipboard as text, and VS Code's integrated terminal
 * reads nothing else: a pick of several images made for a terminal also lists
 * its images as files on one line, the way terminals paste dropped files.
 * Pure C99, no allocation.
 */
#ifndef TMT_CLIP_TERMINAL_H
#define TMT_CLIP_TERMINAL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when a pick should carry that line: two or more images, no other kind of
 * card, and the app it is for hosts a terminal. 0 otherwise. */
int clip_terminal_wants_paths(size_t image_count, size_t other_count, int target_is_terminal);

/* 1 when a pick mixes images with text cards (Text, Link, Password) and holds
 * no files: it is written as one combined item (rich text plus a plain-text
 * line), or pasted into a terminal as two pastes (the image paths, then the
 * text). 0 otherwise. */
int clip_pick_is_mixed(size_t image_count, size_t text_count, size_t file_count);

/* Writes paths[0..count) as one NUL-terminated line into out: the paths in
 * order, separated by one space, each byte of " !\"#$&'()*,;<=>?[\\]^`{|}~"
 * preceded by a backslash, other bytes (UTF-8 included) copied. Returns the
 * line length; 0, with out[0] = '\0' when cap > 0, when count is 0, a path is
 * NULL, empty or holds a control byte (< 0x20 or 0x7F), or the line and its
 * NUL do not fit in cap. */
size_t clip_terminal_paths_line(const char *const *paths, size_t count, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
