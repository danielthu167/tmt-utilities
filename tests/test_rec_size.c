// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_size.h"
#include "test_util.h"

int main(void)
{
    RecSize s = rec_fit_size(3024, 1964, REC_MAX_SIDE_HEVC);
    CHECK(s.width == 3024 && s.height == 1964);

    s = rec_fit_size(1001, 601, REC_MAX_SIDE_HEVC);   /* odd -> even, rounded down */
    CHECK(s.width == 1000 && s.height == 600);

    s = rec_fit_size(6016, 3384, REC_MAX_SIDE_H264);  /* 6K display, H.264 cap */
    CHECK(s.width == 4096);
    CHECK(s.height == 2304);

    s = rec_fit_size(3384, 6016, REC_MAX_SIDE_H264);  /* portrait */
    CHECK(s.height == 4096 && s.width == 2304);

    s = rec_fit_size(1, 1, REC_MAX_SIDE_HEVC);        /* tiny area floors to 2x2 */
    CHECK(s.width == 2 && s.height == 2);

    s = rec_fit_size(0, 500, REC_MAX_SIDE_HEVC);
    CHECK(s.width == 0 && s.height == 0);
    s = rec_fit_size(500, 500, 0);
    CHECK(s.width == 0 && s.height == 0);
    return TEST_RESULT();
}
