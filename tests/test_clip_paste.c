// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_paste.h"
#include "test_util.h"

int main(void)
{
    CHECK(clip_paste_target_wants_file("com.apple.Photos") == 1);
    CHECK(clip_paste_target_wants_file("com.apple.photos") == 0);   /* exact match */
    CHECK(clip_paste_target_wants_file("com.apple.finder") == 1);
    CHECK(clip_paste_target_wants_file("com.google.Chrome") == 0);
    CHECK(clip_paste_target_wants_file("com.apple.Preview") == 0);
    CHECK(clip_paste_target_wants_file("") == 0);
    CHECK(clip_paste_target_wants_file(NULL) == 0);

    CHECK(clip_paste_target_reads_rtfd("com.apple.Notes") == 1);
    CHECK(clip_paste_target_reads_rtfd("com.google.Chrome") == 0);
    CHECK(clip_paste_target_reads_rtfd("com.apple.Terminal") == 0);
    CHECK(clip_paste_target_reads_rtfd(NULL) == 0);

    {
        /* image, text, text, image, image, text: click order kept, no regrouping */
        const int kinds[] = { 1, 0, 0, 1, 1, 0 };
        size_t ends[8];
        CHECK(clip_paste_runs(kinds, 6, ends, 8) == 4);
        CHECK(ends[0] == 1 && ends[1] == 3 && ends[2] == 5 && ends[3] == 6);
        CHECK(clip_paste_runs(kinds, 6, ends, 2) == 4);   /* count even when cap is short */
        CHECK(clip_paste_runs(kinds, 1, ends, 8) == 1 && ends[0] == 1);
        CHECK(clip_paste_runs(kinds, 0, ends, 8) == 0);
        CHECK(clip_paste_runs(NULL, 3, ends, 8) == 0);
    }
    return TEST_RESULT();
}
