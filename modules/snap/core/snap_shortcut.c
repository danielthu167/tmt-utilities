// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_shortcut.h"

#include <stdio.h>

static const SnapShortcutPair kPairs[SNAP_SHORTCUT_PAIR_COUNT] = {
    { SNAP_MOD_CTRL | SNAP_MOD_ALT, 'S', 'F' },
    { SNAP_MOD_CTRL | SNAP_MOD_ALT, '4', '3' },
    { SNAP_MOD_CTRL | SNAP_MOD_SHIFT, 'S', 'F' },
};

int snap_shortcut_index(long stored)
{
    return stored >= 0 && stored < SNAP_SHORTCUT_PAIR_COUNT ? (int)stored : 0;
}

const SnapShortcutPair *snap_shortcut_pair(long index)
{
    return &kPairs[snap_shortcut_index(index)];
}

static int key_ok(char key)
{
    return (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9');
}

int snap_shortcut_label(unsigned modifiers, char key, char *buf, size_t size)
{
    int n;
    if (!buf || size == 0)
        return -1;
    buf[0] = '\0';
    if (!key_ok(key) || !(modifiers & (SNAP_MOD_CTRL | SNAP_MOD_ALT | SNAP_MOD_SHIFT)))
        return -1;
    n = snprintf(buf, size, "%s%s%s%c", (modifiers & SNAP_MOD_CTRL) ? "Ctrl+" : "",
                 (modifiers & SNAP_MOD_ALT) ? "Alt+" : "", (modifiers & SNAP_MOD_SHIFT) ? "Shift+" : "", key);
    if (n < 0 || (size_t)n >= size) {
        buf[0] = '\0';
        return -1;
    }
    return n;
}

int snap_shortcut_pair_label(const SnapShortcutPair *pair, char *buf, size_t size)
{
    char area[32], screen[32];
    int n;
    if (!buf || size == 0)
        return -1;
    buf[0] = '\0';
    if (!pair || snap_shortcut_label(pair->modifiers, pair->area_key, area, sizeof(area)) < 0 ||
        snap_shortcut_label(pair->modifiers, pair->screen_key, screen, sizeof(screen)) < 0)
        return -1;
    n = snprintf(buf, size, "%s / %s", area, screen);
    if (n < 0 || (size_t)n >= size) {
        buf[0] = '\0';
        return -1;
    }
    return n;
}
