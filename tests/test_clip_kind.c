// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_kind.h"
#include "test_util.h"

#include <string.h>

static int pw(const char *s)
{
    return clip_kind_password_ok(s, strlen(s), (uint32_t)strlen(s));
}

static int is_link(const char *s)
{
    return clip_kind_link_ok(s, strlen(s));
}

static int conv(ClipKind from, ClipKind to, const char *s)
{
    return clip_kind_can_convert(from, to, s, strlen(s), (uint32_t)strlen(s));
}

int main(void)
{
    char buf[CLIP_PASSWORD_MAX_CHARS + 2];

    /* Password: one line, no edge whitespace, length cap. */
    CHECK(pw("hunter2") == 1);
    CHECK(pw("p a s s") == 1);          /* inner spaces are fine */
    CHECK(pw("") == 0);
    CHECK(pw(" lead") == 0);
    CHECK(pw("trail ") == 0);
    CHECK(pw("tab\t") == 0);
    CHECK(pw("two\nlines") == 0);
    CHECK(pw("cr\rx") == 0);
    memset(buf, 'a', CLIP_PASSWORD_MAX_CHARS);
    buf[CLIP_PASSWORD_MAX_CHARS] = '\0';
    CHECK(pw(buf) == 1);
    buf[CLIP_PASSWORD_MAX_CHARS] = 'a';
    buf[CLIP_PASSWORD_MAX_CHARS + 1] = '\0';
    CHECK(pw(buf) == 0);
    /* char_count, not bytes, is what the cap applies to. */
    CHECK(clip_kind_password_ok("\xc3\xa9\xc3\xa9", 4, 2) == 1);

    /* Link: mirrors the capture rule (http/https + host, no whitespace). */
    CHECK(is_link("https://example.com") == 1);
    CHECK(is_link("HTTP://example.com/a?b#c") == 1);
    CHECK(is_link("https://user@host:8080/x") == 1);
    CHECK(is_link("https://") == 0);
    CHECK(is_link("https:///path") == 0);
    CHECK(is_link("https://user@/x") == 0);
    CHECK(is_link("ftp://example.com") == 0);
    CHECK(is_link("example.com") == 0);
    CHECK(is_link("https://a.com b") == 0);
    CHECK(is_link(" https://a.com") == 0);
    CHECK(is_link("") == 0);

    /* Conversions. */
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_PASSWORD, "hunter2") == 1);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_PASSWORD, "a\nb") == 0);
    CHECK(conv(CLIP_KIND_PASSWORD, CLIP_KIND_TEXT, "hunter2") == 1);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_LINK, "https://a.com") == 1);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_LINK, "hello") == 0);
    CHECK(conv(CLIP_KIND_LINK, CLIP_KIND_TEXT, "https://a.com") == 1);
    CHECK(conv(CLIP_KIND_LINK, CLIP_KIND_PASSWORD, "https://a.com") == 1);
    CHECK(conv(CLIP_KIND_PASSWORD, CLIP_KIND_LINK, "https://a.com") == 1);
    CHECK(conv(CLIP_KIND_PASSWORD, CLIP_KIND_LINK, "hunter2") == 0);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_TEXT, "x") == 0);
    CHECK(conv(CLIP_KIND_IMAGE, CLIP_KIND_TEXT, "x") == 0);
    CHECK(conv(CLIP_KIND_FILE, CLIP_KIND_PASSWORD, "x") == 0);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_IMAGE, "x") == 0);
    CHECK(conv(CLIP_KIND_TEXT, CLIP_KIND_FILE, "x") == 0);

    return TEST_RESULT();
}
