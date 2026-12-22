// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_shortcut.h"
#include "test_util.h"

int main(void)
{
    char buf[64], tiny[8];
    const SnapShortcutPair *p;

    /* A stored index outside the table is the default pair. */
    CHECK(snap_shortcut_index(0) == 0);
    CHECK(snap_shortcut_index(2) == 2);
    CHECK(snap_shortcut_index(-1) == 0);
    CHECK(snap_shortcut_index(SNAP_SHORTCUT_PAIR_COUNT) == 0);
    CHECK(snap_shortcut_pair(99) == snap_shortcut_pair(0));

    /* The default: the letters the macOS app uses (S area, F full display). */
    p = snap_shortcut_pair(0);
    CHECK(p->modifiers == (SNAP_MOD_CTRL | SNAP_MOD_ALT) && p->area_key == 'S' && p->screen_key == 'F');
    CHECK(snap_shortcut_pair_label(p, buf, sizeof(buf)) == 23);
    CHECK_STR(buf, "Ctrl+Alt+S / Ctrl+Alt+F");
    CHECK(snap_shortcut_pair_label(snap_shortcut_pair(1), buf, sizeof(buf)) > 0);
    CHECK_STR(buf, "Ctrl+Alt+4 / Ctrl+Alt+3");
    CHECK(snap_shortcut_pair_label(snap_shortcut_pair(2), buf, sizeof(buf)) > 0);
    CHECK_STR(buf, "Ctrl+Shift+S / Ctrl+Shift+F");

    /* No two pairs share a shortcut, and a pair's two shortcuts differ. */
    for (int i = 0; i < SNAP_SHORTCUT_PAIR_COUNT; i++) {
        const SnapShortcutPair *a = snap_shortcut_pair(i);
        CHECK(a->area_key != a->screen_key);
        for (int j = i + 1; j < SNAP_SHORTCUT_PAIR_COUNT; j++) {
            const SnapShortcutPair *b = snap_shortcut_pair(j);
            CHECK(a->modifiers != b->modifiers || (a->area_key != b->area_key && a->area_key != b->screen_key &&
                                                   a->screen_key != b->area_key && a->screen_key != b->screen_key));
        }
    }

    CHECK(snap_shortcut_label(SNAP_MOD_CTRL | SNAP_MOD_ALT | SNAP_MOD_SHIFT, 'Z', buf, sizeof(buf)) == 16);
    CHECK_STR(buf, "Ctrl+Alt+Shift+Z");
    /* Bad input leaves an empty string. */
    CHECK(snap_shortcut_label(0, 'S', buf, sizeof(buf)) == -1 && buf[0] == '\0');
    CHECK(snap_shortcut_label(SNAP_MOD_CTRL, '+', buf, sizeof(buf)) == -1 && buf[0] == '\0');
    CHECK(snap_shortcut_label(SNAP_MOD_CTRL | SNAP_MOD_ALT, 'S', tiny, sizeof(tiny)) == -1 && tiny[0] == '\0');
    CHECK(snap_shortcut_pair_label(p, tiny, sizeof(tiny)) == -1 && tiny[0] == '\0');
    CHECK(snap_shortcut_pair_label(NULL, buf, sizeof(buf)) == -1);
    CHECK(snap_shortcut_label(SNAP_MOD_CTRL, 'S', NULL, 0) == -1);
    return TEST_RESULT();
}
