// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Text heuristics used by TEXT/LINK cards: a line count for the footer, and
 * a quick "looks like source code" signal used to switch the card body to a
 * monospaced font. Pure C99, no allocation.
 */
#ifndef TMT_CLIP_TEXT_H
#define TMT_CLIP_TEXT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Number of lines in UTF-8 text: 1 + count of '\n', ignoring one trailing
 * '\n'. 0 for len 0. */
uint32_t clip_text_line_count(const char *utf8, size_t len);

/* 1 when the text looks like source code: at least 2 of these signals in the
 * first 4096 bytes: a line starting with 2+ spaces or a tab followed by a
 * non-space; '{' or '}' present; a line ending with ';'; "=>" or "->" or
 * "==" or "!=" present; "#include", "import ", "func ", "def ", "const ",
 * "let ", "var ", "return " present. 0 otherwise. */
int clip_text_looks_like_code(const char *utf8, size_t len);

/* Card notes: at most CLIP_NOTE_MAX_CHARS code points of UTF-8. */
#define CLIP_NOTE_MAX_CHARS 200
#define CLIP_NOTE_MAX_BYTES (CLIP_NOTE_MAX_CHARS * 4 + 1)

/* Normalizes a typed note into `out` (NUL-terminated): '\r', '\n' and '\t'
 * become spaces ("\r\n" becomes one), surrounding spaces are trimmed, and the text is cut to
 * CLIP_NOTE_MAX_CHARS code points (and to out_size - 1 bytes) on a code
 * point boundary. Returns the byte length; 0 means "no note". */
size_t clip_note_normalize(const char *utf8, size_t len, char *out, size_t out_size);

#ifdef __cplusplus
}
#endif

#endif
