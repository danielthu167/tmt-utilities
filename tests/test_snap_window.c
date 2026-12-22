// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_window.h"
#include "test_util.h"

#include <string.h>

static void set_px(uint8_t *px, uint8_t grey, uint8_t alpha)
{
    px[0] = px[1] = px[2] = grey;
    px[3] = alpha;
}

int main(void)
{
    /* Front to back: a small window above a big one. */
    SnapWindowInfo list[] = {
        { 10, { 100, 100, 200, 100 }, 1, 0, 0 },
        { 20, { 0, 0, 800, 600 }, 2, 0, 0 },
        { 30, { 50, 50, 0, 0 }, 3, 0, 0 },    /* empty: never hit */
    };
    CHECK(snap_window_hit(list, 3, (SnapPoint){ 150, 150 }) == 0);   /* topmost wins */
    CHECK(snap_window_hit(list, 3, (SnapPoint){ 10, 10 }) == 1);
    CHECK(snap_window_hit(list, 3, (SnapPoint){ 50, 50 }) == 1);     /* empty skipped */
    CHECK(snap_window_hit(list, 3, (SnapPoint){ 900, 10 }) == -1);   /* bare desktop */
    /* Edges: left/top inside, right/bottom outside (half-open). */
    CHECK(snap_window_hit(list, 1, (SnapPoint){ 100, 100 }) == 0);
    CHECK(snap_window_hit(list, 1, (SnapPoint){ 300, 150 }) == -1);
    CHECK(snap_window_hit(list, 1, (SnapPoint){ 150, 200 }) == -1);
    CHECK(snap_window_hit(NULL, 0, (SnapPoint){ 1, 1 }) == -1);

    /* Stacked windows of one app (Chrome: tabs, toolbar, their container, the page). */
    SnapWindowInfo chrome[] = {
        { 1, { 0, 38, 1710, 41 }, 7, 0, 0 },     /* tab strip */
        { 2, { 0, 79, 1710, 81 }, 7, 0, 0 },     /* toolbar: only touches the page */
        { 3, { 0, 38, 1710, 158 }, 7, 0, 0 },    /* container: overlaps the page */
        { 9, { 100, 300, 400, 300 }, 8, 0, 0 },  /* another app, in between */
        { 4, { 0, 160, 1710, 952 }, 7, 0, 0 },   /* the page */
    };
    CHECK(snap_window_merge_stacks(chrome, 5) == 2);
    /* The union sits where the page was: the other app's window stays in front of it. */
    CHECK(chrome[0].id == 9 && chrome[0].flags == 0);
    CHECK(chrome[1].id == 4 && chrome[1].frame.y == 38 && chrome[1].frame.h == 1074);
    CHECK((chrome[1].flags & SNAP_WINDOW_GROUP) != 0);
    CHECK(snap_window_hit(chrome, 2, (SnapPoint){ 150, 350 }) == 0);   /* the other app */
    CHECK(snap_window_hit(chrome, 2, (SnapPoint){ 900, 100 }) == 1);   /* the toolbar: whole Chrome */
    /* Above the page (tab strip, toolbar) is the header; the page itself is not. */
    CHECK(chrome[1].body_y == 160);
    CHECK(snap_window_in_header(&chrome[1], (SnapPoint){ 1200, 50 }) == 1);   /* empty tab strip */
    CHECK(snap_window_in_header(&chrome[1], (SnapPoint){ 1200, 159 }) == 1);
    CHECK(snap_window_in_header(&chrome[1], (SnapPoint){ 1200, 160 }) == 0);
    CHECK(snap_window_in_header(&chrome[0], (SnapPoint){ 150, 350 }) == 0);   /* not a group */
    CHECK(snap_window_in_header(NULL, (SnapPoint){ 0, 0 }) == 0);
    /* Two groups side by side stay two. */
    SnapWindowInfo pair[] = {
        { 1, { 0, 0, 800, 50 }, 7, 0, 0 },
        { 2, { 900, 0, 800, 50 }, 7, 0, 0 },
        { 3, { 0, 40, 800, 400 }, 7, 0, 0 },
        { 4, { 900, 40, 800, 400 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(pair, 4) == 2);
    CHECK(pair[0].id == 3 && pair[0].frame.h == 440 && pair[1].id == 4 && pair[1].frame.x == 900);
    /* Tiled edge to edge: two windows, not one. */
    SnapWindowInfo tiled[] = {
        { 1, { 0, 0, 800, 400 }, 7, 0, 0 },
        { 2, { 0, 400, 800, 400 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(tiled, 2) == 2);
    CHECK(tiled[0].flags == 0 && tiled[1].frame.y == 400);
    /* Overlapping but another app, another width, another level, or the Dock bar: apart. */
    SnapWindowInfo apart[] = {
        { 1, { 0, 0, 800, 400 }, 7, 0, 0 },
        { 2, { 0, 100, 800, 100 }, 8, 0, 0 },
        { 3, { 0, 100, 600, 100 }, 7, 0, 0 },
        { 4, { 0, 100, 800, 100 }, 7, SNAP_WINDOW_FLOATING, 0 },
        { 5, { 0, 100, 800, 100 }, 7, SNAP_WINDOW_AREA_ONLY, 0 },
    };
    CHECK(snap_window_merge_stacks(apart, 5) == 5);
    /* Maximized windows of one app stacked on each other (VS Code, one per project), or two
     * overlapping windows neither of which is a strip: apart. */
    SnapWindowInfo code[] = {
        { 1, { 0, 38, 1710, 985 }, 7, 0, 0 },
        { 2, { 0, 37, 1710, 986 }, 7, 0, 0 },
        { 3, { 0, 37, 1710, 986 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(code, 3) == 3 && code[0].flags == 0);
    SnapWindowInfo resized[] = {
        { 1, { 0, 0, 800, 400 }, 7, 0, 0 },
        { 2, { 0, 100, 800, 600 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(resized, 2) == 2);
    /* Left edge / width within 1 pt still stack. */
    SnapWindowInfo near[] = {
        { 1, { 0.5, 0, 800, 50 }, 7, 0, 0 },
        { 2, { 0, 40, 800.5, 400 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(near, 2) == 1 && near[0].frame.h == 440);
    CHECK(snap_window_merge_stacks(NULL, 0) == 0);
    /* 1 pt wide windows: a merged (zero-width) member never stacks again. This used to loop forever. */
    SnapWindowInfo thin[] = {
        { 1, { 0, 0, 1, 100 }, 7, 0, 0 },
        { 2, { 0, 10, 1, 10 }, 7, 0, 0 },
    };
    CHECK(snap_window_merge_stacks(thin, 2) == 1 && thin[0].frame.h == 100);

    /* Click: moved at most the threshold (distance). */
    SnapPoint a = { 10, 10 };
    CHECK(snap_is_click(a, (SnapPoint){ 10, 10 }, SNAP_CLICK_THRESHOLD) == 1);
    CHECK(snap_is_click(a, (SnapPoint){ 13, 12 }, SNAP_CLICK_THRESHOLD) == 1);   /* 3.6 pt */
    CHECK(snap_is_click(a, (SnapPoint){ 14, 10 }, SNAP_CLICK_THRESHOLD) == 1);   /* exactly 4 */
    CHECK(snap_is_click(a, (SnapPoint){ 14, 13 }, SNAP_CLICK_THRESHOLD) == 0);   /* 5 pt */
    /* Region pick: chain[0] under the pointer, then ancestors. Window 1000 x 800. */
    SnapRect win = { 0, 0, 1000, 800 };
    SnapElementNode editor[] = {
        { SNAP_ELEMENT_LEAF, { 100, 100, 30, 14 } },          /* a word of text */
        { SNAP_ELEMENT_CONTAINER, { 90, 90, 20, 300 } },      /* too narrow: climbs */
        { SNAP_ELEMENT_CONTAINER, { 80, 60, 600, 700 } },     /* the editor */
        { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 800 } },
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(editor, 5, win, SNAP_ELEMENT_MIN_SIDE, 0) == 2);
    /* Title bar: small group, then a container as big as the window → whole window. */
    SnapElementNode title[] = {
        { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 30 } },
        { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 800 } },
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(title, 3, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    /* Tall unified toolbar (Safari/Finder style) along the window top → whole window. */
    SnapElementNode toolbar[] = {
        { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 52 } },
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(toolbar, 2, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    /* A browser's bars stacked under the tab strip (toolbar, bookmarks) are the header too. */
    SnapElementNode browserBar[] = {
        { SNAP_ELEMENT_LEAF, { 400, 60, 300, 24 } },         /* the address field */
        { SNAP_ELEMENT_CONTAINER, { 0, 41, 1000, 81 } },     /* toolbar below the tabs */
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(browserBar, 3, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    SnapElementNode bookmarks[] = { { SNAP_ELEMENT_CONTAINER, { 0, 122, 1000, 76 } } };
    CHECK(snap_element_pick(bookmarks, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    /* Past the header zone: a full-width band ending at 260 pt is a region. */
    SnapElementNode banner[] = { { SNAP_ELEMENT_CONTAINER, { 0, 160, 1000, 100 } } };
    CHECK(snap_element_pick(banner, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* Header strip (tabs + breadcrumb) on top of an editor group → the whole group. */
    SnapElementNode header[] = {
        { SNAP_ELEMENT_LEAF, { 320, 100, 80, 20 } },          /* a tab */
        { SNAP_ELEMENT_CONTAINER, { 300, 100, 600, 70 } },    /* tabs + breadcrumb */
        { SNAP_ELEMENT_CONTAINER, { 300, 100, 600, 600 } },   /* the editor group */
        { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 800 } },
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(header, 5, win, SNAP_ELEMENT_MIN_SIDE, 0) == 2);
    /* The text area below that header stays its own region. */
    SnapElementNode text[] = {
        { SNAP_ELEMENT_CONTAINER, { 300, 170, 600, 530 } },
        { SNAP_ELEMENT_CONTAINER, { 300, 100, 600, 600 } },
    };
    CHECK(snap_element_pick(text, 2, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* A narrow box at the parent's top is not a header. */
    SnapElementNode corner[] = {
        { SNAP_ELEMENT_CONTAINER, { 300, 100, 200, 70 } },
        { SNAP_ELEMENT_CONTAINER, { 300, 100, 600, 600 } },
    };
    CHECK(snap_element_pick(corner, 2, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* A full-width panel lower down is still a region. */
    SnapElementNode footer[] = { { SNAP_ELEMENT_CONTAINER, { 0, 600, 1000, 200 } } };
    CHECK(snap_element_pick(footer, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* A toolbar inside a panel (VS Code's view actions) is not the window: climb. */
    SnapElementNode actions[] = {
        { SNAP_ELEMENT_LEAF, { 199, 135, 20, 20 } },
        { SNAP_ELEMENT_TOOLBAR, { 171, 135, 168, 20 } },
        { SNAP_ELEMENT_CONTAINER, { 50, 100, 300, 600 } },    /* the Source Control view */
        { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } },
    };
    CHECK(snap_element_pick(actions, 4, win, SNAP_ELEMENT_MIN_SIDE, 0) == 2);
    /* A toolbar across the window top is the window. */
    SnapElementNode topbar[] = {
        { SNAP_ELEMENT_TOOLBAR, { 0, 0, 1000, 52 } },
        { SNAP_ELEMENT_CONTAINER, { 0, 52, 1000, 748 } },
    };
    CHECK(snap_element_pick(topbar, 2, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    /* Straight to the window node. */
    SnapElementNode bare[] = { { SNAP_ELEMENT_WINDOW, { 0, 0, 1000, 800 } } };
    CHECK(snap_element_pick(bare, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    /* 90 % of the window area counts as the window; just under is a region. */
    SnapElementNode big[] = { { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 720 } } };
    CHECK(snap_element_pick(big, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    SnapElementNode almost[] = { { SNAP_ELEMENT_CONTAINER, { 0, 0, 1000, 719 } } };
    CHECK(snap_element_pick(almost, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* A popover: its body sits inside a frame padded for the arrow and
     * margin, well under 90 % of it → still the window. */
    SnapRect pop = { 0, 0, 300, 280 };
    SnapElementNode body[] = { { SNAP_ELEMENT_CONTAINER, { 10, 22, 280, 248 } } };
    CHECK(snap_element_pick(body, 1, pop, SNAP_ELEMENT_MIN_SIDE, SNAP_WINDOW_BODY_MARGIN) == -1);
    /* A normal window (margin 0): the same inset table stays a region. */
    CHECK(snap_element_pick(body, 1, pop, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* One edge further in than the margin: a region. */
    SnapElementNode inner[] = { { SNAP_ELEMENT_CONTAINER, { 10, 22, 280, 200 } } };
    CHECK(snap_element_pick(inner, 1, pop, SNAP_ELEMENT_MIN_SIDE, SNAP_WINDOW_BODY_MARGIN) == 0);
    /* Exactly the minimum side is kept. */
    SnapElementNode min[] = { { SNAP_ELEMENT_CONTAINER, { 5, 5, 40, 40 } } };
    CHECK(snap_element_pick(min, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == 0);
    /* Leaves never win, however large; empty chain → window. */
    SnapElementNode leaf[] = { { SNAP_ELEMENT_LEAF, { 0, 0, 300, 300 } } };
    CHECK(snap_element_pick(leaf, 1, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);
    CHECK(snap_element_pick(NULL, 0, win, SNAP_ELEMENT_MIN_SIDE, 0) == -1);

    /* Window list filter. Levels as on macOS: normal 0, screen saver 1000. */
    CHECK(snap_window_filter(0, 0, 1000, 1.0, 0, 0) == SNAP_FILTER_KEEP);
    CHECK(snap_window_filter(0, 0, 1000, 1.0, 1, 0) == SNAP_FILTER_KEEP);          /* fullscreen app */
    CHECK(snap_window_filter(0, 0, 1000, 0.0, 0, 0) == SNAP_FILTER_SKIP);          /* transparent */
    CHECK(snap_window_filter(0, 0, 1000, 0.0, 0, 1) == SNAP_FILTER_SKIP);          /* pinned too */
    CHECK(snap_window_filter(1000, 0, 1000, 1.0, 1, 0) == SNAP_FILTER_SKIP);       /* screen saver */
    CHECK(snap_window_filter(1000, 0, 1000, 1.0, 1, 1) == SNAP_FILTER_KEEP);       /* pinned: Wave */
    CHECK(snap_window_filter(20, 0, 1000, 1.0, 1, 0) == SNAP_FILTER_SYSTEM_LAYER); /* Dock layer */
    CHECK(snap_window_filter(20, 0, 1000, 1.0, 1, 1) == SNAP_FILTER_KEEP);
    CHECK(snap_window_filter(20, 0, 1000, 1.0, 0, 0) == SNAP_FILTER_KEEP);         /* menu */

    /* Shape trim, BGRA. 20 x 12: transparent margin, light body at x 2..17 /
     * y 3..10 with soft corners, a 4-px arrow above it. */
    static uint8_t px[12][20][4];
    for (int y = 3; y <= 10; y++)
        for (int x = 2; x <= 17; x++)
            set_px(px[y][x], 200, 255);
    px[3][2][3] = px[3][17][3] = px[10][2][3] = px[10][17][3] = 60;   /* antialiased corners */
    for (int x = 8; x <= 11; x++) {
        set_px(px[2][x], 200, 255);                                    /* arrow */
        set_px(px[1][x], 200, 255);
    }
    px[0][0][3] = 4;                                                    /* noise under threshold */
    SnapPixelRect r;
    int32_t radius = -1;
    int keyed = -1;
    CHECK(snap_shape_trim(&px[0][0][0], 20 * 4, 20, 12, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(r.x == 2 && r.y == 3 && r.w == 16 && r.h == 8);
    CHECK(keyed == 0 && radius == 0);   /* corners are soft, not empty */
    /* Arrow on the left side, pointing sideways. */
    static uint8_t side[10][12][4];
    for (int y = 0; y < 10; y++)
        for (int x = 3; x < 12; x++)
            set_px(side[y][x], 200, 255);
    set_px(side[4][1], 200, 255);
    set_px(side[4][2], 200, 255);
    set_px(side[5][1], 200, 255);
    set_px(side[5][2], 200, 255);
    CHECK(snap_shape_trim(&side[0][0][0], 12 * 4, 12, 10, SNAP_TRIM_ALPHA_MIN, &r, NULL, NULL) == 1);
    CHECK(r.x == 3 && r.y == 0 && r.w == 9 && r.h == 10);
    /* Opaque window: untouched, nothing keyed (corners differ from each other). */
    static uint8_t solid[40][40][4];
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 40; x++)
            set_px(solid[y][x], (uint8_t)(100 + x), 255);
    CHECK(snap_shape_trim(&solid[0][0][0], 40 * 4, 40, 40, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(r.x == 0 && r.y == 0 && r.w == 40 && r.h == 40 && keyed == 0 && radius == 0);
    /* Square dark backdrop behind a rounded light body (radius 10) with an
     * arrow on top: keyed, trimmed to the body, radius recovered. */
    static uint8_t dark[44][40][4];
    for (int y = 0; y < 44; y++)
        for (int x = 0; x < 40; x++) {
            /* Body x 0..39, y 4..43; corners cut by a circle of radius 10. */
            double cx = x < 10 ? 10 : x > 29 ? 29 : x, cy = y < 14 ? 14 : y > 33 ? 33 : y;
            int in = y >= 4 && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= 100;
            set_px(dark[y][x], in ? 200 : 41, 255);
        }
    for (int y = 1; y < 4; y++)
        for (int x = 18; x < 22; x++)
            set_px(dark[y][x], 200, 255);
    CHECK(snap_shape_trim(&dark[0][0][0], 40 * 4, 40, 44, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(keyed == 1);
    CHECK(r.x == 0 && r.y == 4 && r.w == 40 && r.h == 40);
    CHECK(radius >= 8 && radius <= 12);
    /* Backdrop only on the left corners, right ones transparent: still keyed. */
    for (int y = 0; y < 44; y++)
        for (int x = 20; x < 40; x++)
            if (dark[y][x][0] == 41)
                set_px(dark[y][x], 0, 0);
    CHECK(snap_shape_trim(&dark[0][0][0], 40 * 4, 40, 44, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(keyed == 1 && r.x == 0 && r.y == 4 && r.w == 40 && r.h == 40);
    /* The same inside a transparent margin (as ScreenCaptureKit returns it). */
    static uint8_t padded[50][46][4];
    for (int y = 0; y < 44; y++)
        for (int x = 0; x < 40; x++)
            memcpy(padded[y + 3][x + 3], dark[y][x], 4);
    CHECK(snap_shape_trim(&padded[0][0][0], 46 * 4, 46, 50, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(keyed == 1 && r.x == 3 && r.y == 7 && r.w == 40 && r.h == 40);
    CHECK(radius >= 8 && radius <= 12);
    /* A square window with a plain frame of one colour: not a backdrop, kept whole. */
    static uint8_t framed[30][30][4];
    for (int y = 0; y < 30; y++)
        for (int x = 0; x < 30; x++)
            set_px(framed[y][x], (x < 3 || x > 26 || y < 3 || y > 26) ? 255 : 90, 255);
    CHECK(snap_shape_trim(&framed[0][0][0], 30 * 4, 30, 30, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(keyed == 0 && r.x == 0 && r.y == 0 && r.w == 30 && r.h == 30);
    /* Letterboxed video: black bands top and bottom, picture reaching the
     * left/right edges. The bands are content: not keyed, nothing cut. */
    static uint8_t letterbox[60][100][4];
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < 100; x++)
            set_px(letterbox[y][x], (y < 10 || y >= 50) ? 0 : (uint8_t)(50 + x), 255);
    CHECK(snap_shape_trim(&letterbox[0][0][0], 100 * 4, 100, 60, SNAP_TRIM_ALPHA_MIN, &r, &radius, &keyed) == 1);
    CHECK(keyed == 0 && r.x == 0 && r.y == 0 && r.w == 100 && r.h == 60);
    /* Rows narrower than 4 bytes per pixel are refused. */
    CHECK(snap_shape_trim(&letterbox[0][0][0], 100, 100, 60, SNAP_TRIM_ALPHA_MIN, &r, NULL, NULL) == 0);
    /* Nothing visible. */
    static uint8_t empty[2][2][4];
    CHECK(snap_shape_trim(&empty[0][0][0], 8, 2, 2, SNAP_TRIM_ALPHA_MIN, &r, NULL, NULL) == 0);
    CHECK(snap_shape_trim(NULL, 8, 2, 2, SNAP_TRIM_ALPHA_MIN, &r, NULL, NULL) == 0);

    uint32_t ids[] = { 7, 42 };
    CHECK(snap_window_id_in(ids, 2, 42) == 1);
    CHECK(snap_window_id_in(ids, 2, 8) == 0);
    CHECK(snap_window_id_in(NULL, 0, 42) == 0);
    return TEST_RESULT();
}
