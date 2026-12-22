// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "break_fullscreen.h"
#include "test_util.h"

/* On-screen window list of a 1710x1112 display with Chrome maximized (not fullscreen). */
static const BreakWindow kDump[] = {
    {625, 24, 1.0, {0, 0, 1710, 38}},       /* Window Server: menu bar */
    {1092, 21, 1.0, {0, 0, 1710, 1112}},    /* Notification Center */
    {65350, 0, 1.0, {0, 38, 1710, 41}},     /* Chrome tab strip */
    {65350, 0, 1.0, {0, 79, 1710, 81}},     /* Chrome toolbar */
    {65350, 0, 1.0, {0, 38, 1710, 158}},
    {65350, 0, 1.0, {0, 160, 1710, 952}},   /* Chrome page */
};
#define DUMP_COUNT (sizeof(kDump) / sizeof(kDump[0]))

/* An ordinary window filling the display exactly (menu bar set to hide, or a display without a
 * menu bar): the menu bar and Dock windows stay on screen, the Space is a normal one and the
 * app asks for no presentation option. */
static const BreakWindow kMaximizedHiddenMenuBar[] = {
    {625, 24, 1.0, {0, 0, 1710, 38}},       /* Window Server: menu bar */
    {1270, 20, 1.0, {0, 0, 1710, 1112}},    /* Dock */
    {4242, 0, 1.0, {0, 0, 1710, 1112}},     /* the zoomed window */
};

/* Native fullscreen on a notch display: its own Space, the window starts below the menu bar
 * strip, and the app's presentation options are not visible from another process. */
static const BreakWindow kNativeFullscreenNotch[] = {
    {625, 24, 1.0, {0, 0, 1710, 38}},       /* Window Server: menu bar */
    {4242, 0, 1.0, {0, 38, 1710, 32}},      /* title bar strip */
    {4242, 0, 1.0, {0, 38, 1710, 1074}},    /* content */
};

/* A kiosk-style app (hides the menu bar and Dock) with a borderless window over the display. */
static const BreakWindow kKiosk[] = {
    {4242, 0, 1.0, {0, 0, 1710, 1112}},
};

static const BreakDisplay kDisplay = {{0, 0, 1710, 1112}, 0};
static const BreakDisplay kFullscreenSpace = {{0, 0, 1710, 1112}, 1};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static int one(int pid, int layer, double alpha, BreakRect r, unsigned flags)
{
    BreakWindow w = {pid, layer, alpha, r};
    return break_fullscreen_window(&w, 1, pid, flags, &kDisplay, 1);
}

int main(void)
{
    const BreakRect full = {0, 0, 1710, 1112};

    CHECK(break_fullscreen_window(kDump, DUMP_COUNT, 65350, 0, &kDisplay, 1) == 0);
    CHECK(break_fullscreen_window(kDump, DUMP_COUNT, 1092, 0, &kDisplay, 1) == 1);

    /* Maximized with the menu bar hidden: not fullscreen. */
    CHECK(break_fullscreen_window(kMaximizedHiddenMenuBar, COUNT(kMaximizedHiddenMenuBar), 4242, 0,
                                  &kDisplay, 1) == 0);
    /* Same on a second display without a menu bar. */
    {
        BreakDisplay two[2] = {{{0, 0, 1710, 1112}, 0}, {{1710, 0, 1920, 1080}, 0}};
        BreakWindow zoomed = {4242, 0, 1.0, {1710, 0, 1920, 1080}};
        CHECK(break_fullscreen_window(&zoomed, 1, 4242, 0, two, 2) == 0);
        two[1].fullscreen_space = 1;   /* native fullscreen there */
        CHECK(break_fullscreen_window(&zoomed, 1, 4242, 0, two, 2) == 1);
        /* A fullscreen Space on the other display does not count for this window. */
        two[1].fullscreen_space = 0;
        two[0].fullscreen_space = 1;
        CHECK(break_fullscreen_window(&zoomed, 1, 4242, 0, two, 2) == 0);
    }

    /* Native fullscreen: its Space counts even though the window leaves the menu bar strip. */
    CHECK(break_fullscreen_window(kNativeFullscreenNotch, COUNT(kNativeFullscreenNotch), 4242, 0,
                                  &kFullscreenSpace, 1) == 1);
    CHECK(break_fullscreen_window(kNativeFullscreenNotch, COUNT(kNativeFullscreenNotch), 4242, 0,
                                  &kDisplay, 1) == 0);
    CHECK(break_fullscreen_window(kNativeFullscreenNotch, COUNT(kNativeFullscreenNotch), 4242,
                                  BREAK_APP_FULLSCREEN, &kDisplay, 1) == 1);
    /* Another app's fullscreen Space is not the frontmost app's. */
    CHECK(break_fullscreen_window(kNativeFullscreenNotch, COUNT(kNativeFullscreenNotch), 99, 0,
                                  &kFullscreenSpace, 1) == 0);

    /* Kiosk / game: hides the menu bar and covers the display. */
    CHECK(break_fullscreen_window(kKiosk, COUNT(kKiosk), 4242, BREAK_APP_HIDES_MENU_BAR, &kDisplay, 1) == 1);
    CHECK(break_fullscreen_window(kKiosk, COUNT(kKiosk), 4242, 0, &kDisplay, 1) == 0);

    /* Above normal windows (slideshow, captured display) and covering: fullscreen. */
    CHECK(one(65350, 0, 1.0, full, 0) == 0);
    CHECK(one(65350, 25, 1.0, full, 0) == 1);
    CHECK(one(65350, 0, 1.0, (BreakRect){0.5, -0.5, 1709.5, 1112.5}, BREAK_APP_HIDES_MENU_BAR) == 1);
    CHECK(one(65350, 0, 1.0, (BreakRect){0, 0, 1710, 1110}, BREAK_APP_HIDES_MENU_BAR) == 0);
    CHECK(one(65350, 25, 1.0, (BreakRect){0, 0, 1710, 1110}, 0) == 0);
    CHECK(one(65350, 25, 0.0, full, 0) == 0);
    CHECK(one(65350, -1, 1.0, full, BREAK_APP_HIDES_MENU_BAR) == 0);

    /* Covers the second display. */
    {
        BreakDisplay displays[2] = {{{0, 0, 1710, 1112}, 0}, {{1710, 0, 1920, 1080}, 0}};
        BreakWindow second = {65350, 25, 1.0, {1710, 0, 1920, 1080}};
        CHECK(break_fullscreen_window(&second, 1, 65350, 0, displays, 2) == 1);
        CHECK(break_fullscreen_window(&second, 1, 65350, 0, displays, 1) == 0);
    }

    /* Another app's window never counts. */
    {
        BreakWindow other = {42, 25, 1.0, {0, 0, 1710, 1112}};
        CHECK(break_fullscreen_window(&other, 1, 65350, BREAK_APP_HIDES_MENU_BAR, &kDisplay, 1) == 0);

        CHECK(break_fullscreen_window(&other, 1, 0, 0, &kDisplay, 1) == 0);
        CHECK(break_fullscreen_window(&other, 1, 0, BREAK_APP_FULLSCREEN, &kDisplay, 1) == 0);
        CHECK(break_fullscreen_window(&other, 0, 42, 0, &kDisplay, 1) == 0);
        CHECK(break_fullscreen_window(&other, 1, 42, 0, &kDisplay, 0) == 0);
        CHECK(break_fullscreen_window(NULL, 1, 42, 0, &kDisplay, 1) == 0);
        CHECK(break_fullscreen_window(&other, 1, 42, 0, NULL, 1) == 0);
        CHECK(break_fullscreen_window(&other, 1, 42, 0, &kDisplay, 1) == 1);
    }
    return TEST_RESULT();
}
