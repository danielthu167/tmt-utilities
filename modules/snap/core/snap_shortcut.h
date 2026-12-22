// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * The shortcut pairs (capture an area / capture the full display) Snap offers on a PC
 * keyboard, and their labels. The pairs mirror the three the macOS app offers, in the same
 * order, so a stored index means the same choice everywhere. No OS headers.
 */
#ifndef TMT_SNAP_SHORTCUT_H
#define TMT_SNAP_SHORTCUT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SNAP_MOD_CTRL = 1 << 0,
    SNAP_MOD_ALT = 1 << 1,
    SNAP_MOD_SHIFT = 1 << 2
};

typedef struct {
    unsigned modifiers;   /* SNAP_MOD_* */
    char area_key;        /* 'A'-'Z' or '0'-'9' */
    char screen_key;
} SnapShortcutPair;

/* Pairs offered: 0 Ctrl+Alt+S / Ctrl+Alt+F (default), 1 Ctrl+Alt+4 / Ctrl+Alt+3,
 * 2 Ctrl+Shift+S / Ctrl+Shift+F. */
#define SNAP_SHORTCUT_PAIR_COUNT 3

/* stored when it names a pair, else 0 (the default). */
int snap_shortcut_index(long stored);

/* The pair at index (through snap_shortcut_index, so never NULL). */
const SnapShortcutPair *snap_shortcut_pair(long index);

/* "Ctrl+Alt+S" into buf. Returns the length, or -1 (buf is then "") when it does not fit,
 * no modifier is set or key is not a letter or digit. */
int snap_shortcut_label(unsigned modifiers, char key, char *buf, size_t size);

/* "Ctrl+Alt+S / Ctrl+Alt+F" for a pair into buf; same result rules. */
int snap_shortcut_pair_label(const SnapShortcutPair *pair, char *buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif
