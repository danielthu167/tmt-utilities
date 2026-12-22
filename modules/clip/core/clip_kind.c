// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_kind.h"

static int is_ascii_space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

int clip_kind_password_ok(const char *utf8, size_t len, uint32_t char_count)
{
    size_t i;

    if (len == 0 || char_count == 0 || char_count > CLIP_PASSWORD_MAX_CHARS)
        return 0;
    if (is_ascii_space((unsigned char)utf8[0]) || is_ascii_space((unsigned char)utf8[len - 1]))
        return 0;
    for (i = 0; i < len; i++) {
        if (utf8[i] == '\n' || utf8[i] == '\r' || utf8[i] == '\0')
            return 0;
    }
    return 1;
}

/* Case-insensitive ASCII prefix match; returns the prefix length or 0. */
static size_t prefix(const char *s, size_t len, const char *p)
{
    size_t i;
    for (i = 0; p[i] != '\0'; i++) {
        char c;
        if (i >= len)
            return 0;
        c = s[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != p[i])
            return 0;
    }
    return i;
}

int clip_kind_link_ok(const char *utf8, size_t len)
{
    size_t i, start, host_start;

    for (i = 0; i < len; i++) {
        if (is_ascii_space((unsigned char)utf8[i]) || utf8[i] == '\0')
            return 0;
    }
    start = prefix(utf8, len, "https://");
    if (start == 0)
        start = prefix(utf8, len, "http://");
    if (start == 0)
        return 0;

    /* Authority runs to the first '/', '?' or '#'; the host follows any "user@". */
    host_start = start;
    for (i = start; i < len && utf8[i] != '/' && utf8[i] != '?' && utf8[i] != '#'; i++) {
        if (utf8[i] == '@')
            host_start = i + 1;
    }
    return host_start < len && utf8[host_start] != ':' && utf8[host_start] != '/' &&
           utf8[host_start] != '?' && utf8[host_start] != '#';
}

static int convertible(ClipKind kind)
{
    return kind == CLIP_KIND_TEXT || kind == CLIP_KIND_LINK || kind == CLIP_KIND_PASSWORD;
}

int clip_kind_can_convert(ClipKind from, ClipKind to, const char *utf8, size_t len, uint32_t char_count)
{
    if (from == to || !convertible(from) || !convertible(to))
        return 0;
    switch (to) {
    case CLIP_KIND_TEXT:
        return 1;
    case CLIP_KIND_LINK:
        return clip_kind_link_ok(utf8, len);
    case CLIP_KIND_PASSWORD:
        return clip_kind_password_ok(utf8, len, char_count);
    default:
        return 0;
    }
}
