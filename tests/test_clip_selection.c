// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_selection.h"
#include "test_util.h"

static size_t g_lo, g_hi;

static size_t range(const ClipSelection *s)
{
    return clip_selection_range(s, &g_lo, &g_hi);
}

int main(void)
{
    ClipSelection s;

    /* 5 cards shown: reset selects the first. */
    clip_selection_reset(&s, 5);
    CHECK(range(&s) == 1 && g_lo == 0 && g_hi == 0);

    /* Plain moves collapse to one card. */
    clip_selection_move(&s, 1, 0);
    clip_selection_move(&s, 1, 0);
    CHECK(range(&s) == 1 && g_lo == 2 && g_hi == 2);

    /* Shift+left twice keeps the anchor (2) and grows leftwards. */
    clip_selection_move(&s, -1, 1);
    clip_selection_move(&s, -1, 1);
    CHECK(range(&s) == 3 && g_lo == 0 && g_hi == 2);

    /* Clamped at the start; shrinking back past the anchor flips direction. */
    clip_selection_move(&s, -1, 1);
    CHECK(range(&s) == 3 && g_lo == 0 && g_hi == 2);
    clip_selection_move(&s, 4, 1);
    CHECK(range(&s) == 3 && g_lo == 2 && g_hi == 4);

    /* Clamped at the end. */
    clip_selection_move(&s, 3, 0);
    CHECK(range(&s) == 1 && g_lo == 4 && g_hi == 4);

    /* Shift+click: extend from the anchor to either side. */
    clip_selection_set(&s, 2);
    clip_selection_extend_to(&s, 4);
    CHECK(range(&s) == 3 && g_lo == 2 && g_hi == 4);
    clip_selection_extend_to(&s, 0);
    CHECK(range(&s) == 3 && g_lo == 0 && g_hi == 2);
    clip_selection_extend_to(&s, 99);   /* clamped */
    CHECK(range(&s) == 3 && g_lo == 2 && g_hi == 4);

    /* set clamps too. */
    clip_selection_set(&s, 99);
    CHECK(range(&s) == 1 && g_lo == 4 && g_hi == 4);

    /* Direction: reversed when the cursor is left of the anchor. */
    clip_selection_reset(&s, 5);
    CHECK(clip_selection_is_reversed(&s) == 0);
    clip_selection_set(&s, 3);
    clip_selection_move(&s, -1, 1);
    clip_selection_move(&s, -1, 1);
    CHECK(range(&s) == 3 && g_lo == 1 && g_hi == 3);
    CHECK(clip_selection_is_reversed(&s) == 1);
    clip_selection_set(&s, 1);
    clip_selection_extend_to(&s, 3);
    CHECK(clip_selection_is_reversed(&s) == 0);
    clip_selection_set(&s, 3);
    clip_selection_extend_to(&s, 0);
    CHECK(clip_selection_is_reversed(&s) == 1);

    /* No cards: empty range, moves are no-ops. */
    clip_selection_reset(&s, 0);
    CHECK(range(&s) == 0);
    clip_selection_move(&s, 1, 1);
    clip_selection_extend_to(&s, 3);
    clip_selection_set(&s, 2);
    CHECK(range(&s) == 0);
    CHECK(clip_selection_is_reversed(&s) == 0);

    return TEST_RESULT();
}
