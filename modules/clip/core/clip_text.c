// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_text.h"

#include <string.h>

/* Signals are only checked in the first 4096 bytes (see clip_text.h). */
#define CLIP_TEXT_CODE_SCAN_MAX 4096

uint32_t clip_text_line_count(const char *utf8, size_t len)
{
    size_t i;
    size_t newlines = 0;
    uint32_t lines;

    if (utf8 == NULL || len == 0)
        return 0;

    for (i = 0; i < len; i++) {
        if (utf8[i] == '\n')
            newlines++;
    }
    lines = (uint32_t)(1 + newlines);
    if (utf8[len - 1] == '\n')
        lines -= 1;   /* a single trailing newline does not start a new line */
    return lines;
}

static int is_space_or_tab(char c)
{
    return c == ' ' || c == '\t';
}

/* 1 if `line` starts with 2+ spaces, or a tab, immediately followed by a
 * non-space/tab character. */
static int line_has_indent_signal(const char *line, size_t line_len)
{
    size_t p = 0;

    if (line_len == 0)
        return 0;
    if (line[0] == '\t') {
        p = 1;
    } else {
        size_t spaces = 0;
        while (p < line_len && line[p] == ' ') {
            p++;
            spaces++;
        }
        if (spaces < 2)
            return 0;
    }
    return p < line_len && !is_space_or_tab(line[p]);
}

/* 1 if `needle` occurs anywhere in the first `hay_len` bytes of `hay`. */
static int contains(const char *hay, size_t hay_len, const char *needle)
{
    size_t needle_len = strlen(needle);
    size_t i;

    if (needle_len == 0 || needle_len > hay_len)
        return 0;
    for (i = 0; i + needle_len <= hay_len; i++) {
        if (memcmp(hay + i, needle, needle_len) == 0)
            return 1;
    }
    return 0;
}

int clip_text_looks_like_code(const char *utf8, size_t len)
{
    size_t scan_len = len < CLIP_TEXT_CODE_SCAN_MAX ? len : CLIP_TEXT_CODE_SCAN_MAX;
    size_t line_start = 0;
    size_t i;
    int indent_signal = 0;
    int semicolon_signal = 0;
    int signals = 0;

    if (utf8 == NULL || scan_len == 0)
        return 0;

    /* Walk lines within the scan window; the trailing partial line (no
     * closing '\n' inside the window) is still checked. */
    for (i = 0; i <= scan_len; i++) {
        if (i == scan_len || utf8[i] == '\n') {
            size_t line_len = i - line_start;
            const char *line = utf8 + line_start;
            if (line_len > 0) {
                if (!indent_signal && line_has_indent_signal(line, line_len))
                    indent_signal = 1;
                if (!semicolon_signal && line[line_len - 1] == ';')
                    semicolon_signal = 1;
            }
            line_start = i + 1;
        }
    }
    signals += indent_signal;
    signals += semicolon_signal;

    if (contains(utf8, scan_len, "{") || contains(utf8, scan_len, "}"))
        signals++;

    if (contains(utf8, scan_len, "=>") || contains(utf8, scan_len, "->") ||
        contains(utf8, scan_len, "==") || contains(utf8, scan_len, "!="))
        signals++;

    if (contains(utf8, scan_len, "#include") || contains(utf8, scan_len, "import ") ||
        contains(utf8, scan_len, "func ") || contains(utf8, scan_len, "def ") ||
        contains(utf8, scan_len, "const ") || contains(utf8, scan_len, "let ") ||
        contains(utf8, scan_len, "var ") || contains(utf8, scan_len, "return "))
        signals++;

    return signals >= 2 ? 1 : 0;
}

size_t clip_note_normalize(const char *utf8, size_t len, char *out, size_t out_size)
{
    size_t i = 0, n = 0, chars = 0;

    if (out_size == 0)
        return 0;
    while (i < len && (utf8[i] == ' ' || utf8[i] == '\t' || utf8[i] == '\r' || utf8[i] == '\n'))
        i++;
    while (i < len && chars < CLIP_NOTE_MAX_CHARS) {
        unsigned char c = (unsigned char)utf8[i];
        size_t cp = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        size_t k;
        if (c == '\r' && i + 1 < len && utf8[i + 1] == '\n') {
            i++;   /* CRLF: the '\n' alone becomes the space */
            continue;
        }
        if (i + cp > len || n + cp > out_size - 1)
            break;
        for (k = 0; k < cp; k++) {
            char ch = utf8[i + k];
            out[n + k] = (ch == '\r' || ch == '\n' || ch == '\t') ? ' ' : ch;
        }
        n += cp;
        i += cp;
        chars++;
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    return n;
}
