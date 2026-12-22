// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Contiguous card selection in the picker: an anchor (where the selection
 * started) and a cursor (the card last moved to), over `count` shown cards.
 * Shift+arrow / Shift+click move the cursor and keep the anchor; plain moves
 * collapse the selection to the cursor. Pure C99, no allocation.
 */
#ifndef TMT_CLIP_SELECTION_H
#define TMT_CLIP_SELECTION_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    size_t anchor;
    size_t cursor;
    size_t count;   /* cards shown; 0 = nothing selectable */
} ClipSelection;

/* Selects the first card of `count` (nothing when count is 0). */
void clip_selection_reset(ClipSelection *s, size_t count);

/* Moves the cursor by delta, clamped to the shown cards. With extend the
 * anchor stays (range grows/shrinks); without it the selection collapses to
 * the cursor. */
void clip_selection_move(ClipSelection *s, long delta, int extend);

/* Moves the cursor to index (clamped), keeping the anchor (Shift+click). */
void clip_selection_extend_to(ClipSelection *s, size_t index);

/* Selects just the card at index (clamped). */
void clip_selection_set(ClipSelection *s, size_t index);

/* Selected range [*lo, *hi]; returns its length, 0 when nothing is shown. */
size_t clip_selection_range(const ClipSelection *s, size_t *lo, size_t *hi);

/* 1 when the cursor is before the anchor (the selection grew towards lower
 * indices, e.g. right to left), so selection order is hi..lo; 0 otherwise. */
int clip_selection_is_reversed(const ClipSelection *s);

#ifdef __cplusplus
}
#endif

#endif
