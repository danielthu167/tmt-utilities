// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_selection.h"

static size_t clamp_index(const ClipSelection *s, size_t index)
{
    return index < s->count ? index : s->count - 1;
}

void clip_selection_reset(ClipSelection *s, size_t count)
{
    s->anchor = 0;
    s->cursor = 0;
    s->count = count;
}

void clip_selection_move(ClipSelection *s, long delta, int extend)
{
    long target;

    if (s->count == 0)
        return;
    target = (long)s->cursor + delta;
    if (target < 0)
        target = 0;
    s->cursor = clamp_index(s, (size_t)target);
    if (!extend)
        s->anchor = s->cursor;
}

void clip_selection_extend_to(ClipSelection *s, size_t index)
{
    if (s->count == 0)
        return;
    s->cursor = clamp_index(s, index);
}

void clip_selection_set(ClipSelection *s, size_t index)
{
    if (s->count == 0)
        return;
    s->cursor = clamp_index(s, index);
    s->anchor = s->cursor;
}

size_t clip_selection_range(const ClipSelection *s, size_t *lo, size_t *hi)
{
    if (s->count == 0) {
        *lo = 0;
        *hi = 0;
        return 0;
    }
    *lo = s->anchor < s->cursor ? s->anchor : s->cursor;
    *hi = s->anchor < s->cursor ? s->cursor : s->anchor;
    return *hi - *lo + 1;
}

int clip_selection_is_reversed(const ClipSelection *s)
{
    return s->count > 0 && s->cursor < s->anchor;
}
