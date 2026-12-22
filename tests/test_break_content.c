// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_content.h"
#include "test_util.h"

#define DAY 20260929u

int main(void)
{
    CHECK(break_eye_rest_left_ms(0) == 20000u);
    CHECK(break_eye_rest_left_ms(19999) == 1u);
    CHECK(break_eye_rest_left_ms(20000) == 0u);
    CHECK(break_eye_rest_left_ms(90000) == 0u);
    _Static_assert(BREAK_INHALE_MS + BREAK_EXHALE_MS == 10000u, "one breath is 10 s");

    CHECK(break_tip_index(DAY, 0, 6) == DAY % 6u);
    CHECK(break_tip_index(DAY, 1, 6) == (DAY + 1u) % 6u);
    CHECK(break_tip_index(DAY, 5, 6) == (DAY + 5u) % 6u);
    CHECK(break_tip_index(DAY, 6, 6) == DAY % 6u);
    CHECK(break_tip_index(DAY + 1u, 0, 6) != break_tip_index(DAY, 0, 6));
    for (uint32_t b = 0; b < 20; b++)
        CHECK(break_tip_index(DAY, b, 6) < 6u);
    CHECK(break_tip_index(DAY, 3, 0) == 0u);
    return TEST_RESULT();
}
