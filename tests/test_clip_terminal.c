// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_terminal.h"
#include "test_util.h"

#include <string.h>

/* Runs clip_terminal_paths_line on one path with a roomy buffer. */
static size_t one(const char *path, char *out, size_t cap)
{
    const char *paths[1] = { path };
    return clip_terminal_paths_line(paths, 1, out, cap);
}

int main(void)
{
    char out[256];

    /* Rule: two or more images, nothing else, target hosts a terminal. */
    CHECK(clip_terminal_wants_paths(2, 0, 1) == 1);
    CHECK(clip_terminal_wants_paths(5, 0, 1) == 1);
    CHECK(clip_terminal_wants_paths(1, 0, 1) == 0);
    CHECK(clip_terminal_wants_paths(0, 0, 1) == 0);
    CHECK(clip_terminal_wants_paths(2, 1, 1) == 0);
    CHECK(clip_terminal_wants_paths(2, 0, 0) == 0);

    /* Mixed: images with text cards, no files. */
    CHECK(clip_pick_is_mixed(1, 1, 0) == 1);
    CHECK(clip_pick_is_mixed(2, 3, 0) == 1);
    CHECK(clip_pick_is_mixed(1, 0, 0) == 0);
    CHECK(clip_pick_is_mixed(0, 2, 0) == 0);
    CHECK(clip_pick_is_mixed(1, 1, 1) == 0);

    /* Plain paths, in order, one space apart. */
    {
        const char *paths[2] = { "/a/1.png", "/b/2.png" };
        size_t n = clip_terminal_paths_line(paths, 2, out, sizeof out);
        CHECK(n == 17);
        CHECK_STR(out, "/a/1.png /b/2.png");
    }

    /* Shell metacharacters get a backslash. */
    CHECK(one("/x y/(1)&$.png", out, sizeof out) == strlen("/x\\ y/\\(1\\)\\&\\$.png"));
    CHECK_STR(out, "/x\\ y/\\(1\\)\\&\\$.png");
    CHECK(one("/a'b\"c\\d.png", out, sizeof out) == strlen("/a\\'b\\\"c\\\\d.png"));
    CHECK_STR(out, "/a\\'b\\\"c\\\\d.png");

    /* UTF-8 bytes are copied as is. */
    CHECK(one("/\xe1\xba\xa3nh/1.png", out, sizeof out) == strlen("/\xe1\xba\xa3nh/1.png"));
    CHECK_STR(out, "/\xe1\xba\xa3nh/1.png");

    /* Invalid input: 0 and an empty line. */
    {
        const char *paths[2] = { "/a/1.png", NULL };
        out[0] = 'x';
        CHECK(clip_terminal_paths_line(paths, 0, out, sizeof out) == 0);
        CHECK(out[0] == '\0');
        out[0] = 'x';
        CHECK(clip_terminal_paths_line(paths, 2, out, sizeof out) == 0);
        CHECK(out[0] == '\0');
    }
    out[0] = 'x';
    CHECK(one("", out, sizeof out) == 0);
    CHECK(out[0] == '\0');
    out[0] = 'x';
    CHECK(one("/a\nb.png", out, sizeof out) == 0);
    CHECK(out[0] == '\0');
    out[0] = 'x';
    CHECK(one("/a\tb.png", out, sizeof out) == 0);
    CHECK(out[0] == '\0');
    out[0] = 'x';
    CHECK(one("/a\x7f" "b.png", out, sizeof out) == 0);
    CHECK(out[0] == '\0');

    /* Bounds: the line and its NUL must fit. */
    {
        const char *paths[2] = { "/a/1.png", "/b/2.png" };
        size_t len = strlen("/a/1.png /b/2.png");
        CHECK(clip_terminal_paths_line(paths, 2, out, len + 1) == len);
        CHECK_STR(out, "/a/1.png /b/2.png");
        out[0] = 'x';
        CHECK(clip_terminal_paths_line(paths, 2, out, len) == 0);
        CHECK(out[0] == '\0');
    }

    return TEST_RESULT();
}
