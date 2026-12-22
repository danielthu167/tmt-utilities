// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_text.h"
#include "test_util.h"

#include <string.h>

static uint32_t lines(const char *s)
{
    return clip_text_line_count(s, strlen(s));
}

static int code(const char *s)
{
    return clip_text_looks_like_code(s, strlen(s));
}

static const char *norm(const char *s)
{
    static char out[CLIP_NOTE_MAX_BYTES];
    clip_note_normalize(s, strlen(s), out, sizeof(out));
    return out;
}

int main(void)
{
    /* Line count: 1 + count of '\n', ignoring one trailing '\n'; 0 for empty. */
    CHECK(lines("") == 0);
    CHECK(lines("a") == 1);
    CHECK(lines("a\n") == 1);
    CHECK(lines("a\nb") == 2);
    CHECK(lines("a\nb\n") == 2);
    CHECK(lines("\n\n") == 2);

    /* Code detection: at least 2 signals. */
    CHECK(code("int main() {\n    return 0;\n}") == 1);
    CHECK(code("const x = () => 1;") == 1);
    CHECK(code("def f():\n\treturn 1") == 1);

    /* Plain prose / a bare URL: fewer than 2 signals. */
    CHECK(code("T\xe1\xba\xa1o task t\xe1\xbb\x91i nay 19h l\xe1\xba\xa5y \xc4\x91\xe1\xbb\x93") == 0);
    CHECK(code("Hello world.") == 0);
    CHECK(code("https://github.com") == 0);

    /* Note normalize: trim, newlines/tabs -> one space each, code point cap. */
    CHECK(strcmp(norm(""), "") == 0);
    CHECK(strcmp(norm("   \n\t "), "") == 0);
    CHECK(strcmp(norm("  hello  "), "hello") == 0);
    CHECK(strcmp(norm("a\nb\r\nc\td"), "a b c d") == 0);   /* CRLF is one line break */
    CHECK(strcmp(norm("a\r\rb"), "a  b") == 0);
    {
        char in[600], out[CLIP_NOTE_MAX_BYTES];
        size_t i, n;
        /* 200 x U+1EC7 (3 bytes each): exactly at the cap, kept whole. */
        for (i = 0; i < 200; i++)
            memcpy(in + i * 3, "\xe1\xbb\x87", 3);
        n = clip_note_normalize(in, 600, out, sizeof(out));
        CHECK(n == 600 && out[600] == '\0');
        /* 201 ASCII chars -> 200. */
        memset(in, 'x', 201);
        CHECK(clip_note_normalize(in, 201, out, sizeof(out)) == 200);
        /* A small buffer cuts before a split code point. */
        CHECK(clip_note_normalize("a\xe1\xbb\x87", 4, out, 3) == 1 && strcmp(out, "a") == 0);
        /* Trailing spaces left by the cap are trimmed. */
        memset(in, 'x', 199);
        memcpy(in + 199, "  y", 3);
        CHECK(clip_note_normalize(in, 202, out, sizeof(out)) == 199);
    }

    return TEST_RESULT();
}
