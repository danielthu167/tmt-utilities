// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_loupe.h"
#include "test_util.h"

static int rect_eq(SnapRect r, double x, double y, double w, double h)
{
    return fabs(r.x - x) < 1e-9 && fabs(r.y - y) < 1e-9 && fabs(r.w - w) < 1e-9 && fabs(r.h - h) < 1e-9;
}

static int px_eq(SnapPixelRect p, int32_t x, int32_t y, int32_t w, int32_t h)
{
    return p.x == x && p.y == y && p.w == w && p.h == h;
}

int main(void)
{
    SnapRect bounds = { 0, 0, 1440, 900 };

    /* Placement: bottom-right of the pointer, flipped at the right/bottom edges. */
    CHECK(rect_eq(snap_place_box((SnapPoint){ 100, 100 }, 120, 60, bounds, 12), 112, 112, 120, 60));
    CHECK(rect_eq(snap_place_box((SnapPoint){ 1400, 100 }, 120, 60, bounds, 12), 1268, 112, 120, 60));
    CHECK(rect_eq(snap_place_box((SnapPoint){ 100, 880 }, 120, 60, bounds, 12), 112, 808, 120, 60));
    CHECK(rect_eq(snap_place_box((SnapPoint){ 1400, 880 }, 120, 60, bounds, 12), 1268, 808, 120, 60));

    /* Retina: 15 pt -> 30 px, made odd (31) so there is a centre pixel. */
    SnapPixelRect image2x = { 0, 0, 2880, 1800 };
    SnapLoupe l;
    CHECK(snap_loupe_compute((SnapPoint){ 100.3, 50.8 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(l.px == 200 && l.py == 101 && l.span == 31);
    CHECK_NEAR(l.cell, 120.0 / 31.0, 1e-9);
    CHECK(rect_eq(l.dest, 0, 0, 120, 120));
    CHECK(rect_eq(l.source, 92.5, 43, 15.5, 15.5));

    /* 1x: 15 px, 8 pt per pixel. */
    SnapPixelRect image1x = { 0, 0, 1440, 900 };
    CHECK(snap_loupe_compute((SnapPoint){ 50, 50 }, 1.0, 120, 15, image1x, &l) == 1);
    CHECK(l.span == 15);
    CHECK_NEAR(l.cell, 8, 1e-9);
    CHECK(rect_eq(l.source, 43, 43, 15, 15));

    /* Top-left edge: the part outside the image is left out of dest (drawn black). */
    CHECK(snap_loupe_compute((SnapPoint){ 1, 1 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(l.px == 2 && l.py == 2);
    CHECK(rect_eq(l.dest, 13 * 120.0 / 31, 13 * 120.0 / 31, 18 * 120.0 / 31, 18 * 120.0 / 31));
    CHECK(rect_eq(l.source, 0, 0, 9, 9));

    /* Pointer past the bottom-right edge clamps to the last pixel. */
    CHECK(snap_loupe_compute((SnapPoint){ 2000, 2000 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(l.px == 2879 && l.py == 1799);
    CHECK(rect_eq(l.dest, 0, 0, 16 * 120.0 / 31, 16 * 120.0 / 31));
    CHECK(rect_eq(l.source, 1432, 892, 8, 8));

    /* Empty image: nothing to sample. */
    SnapPixelRect empty = { 0, 0, 0, 0 };
    CHECK(snap_loupe_compute((SnapPoint){ 1, 1 }, 2.0, 120, 15, empty, &l) == 0);

    /* Coordinates: digits, comma, space only. */
    char buf[32];
    CHECK(snap_format_pixel_point(buf, sizeof buf, 200, 101) == 8);
    CHECK_STR(buf, "200, 101");
    CHECK(snap_format_pixel_point(buf, 4, 2879, 1799) < 0);   /* truncated -> error */

    /* Sampled pixels (clamped) and the live capture rect (fixed size, shifted inside). */
    SnapPixelRect cap;
    CHECK(snap_loupe_compute((SnapPoint){ 100.3, 50.8 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(px_eq(l.sample, 185, 86, 31, 31));
    cap = snap_loupe_capture_rect(&l, image2x);
    CHECK(px_eq(cap, 185, 86, 31, 31));
    CHECK(rect_eq(snap_unit_rect(l.sample, cap), 0, 0, 1, 1));

    CHECK(snap_loupe_compute((SnapPoint){ 50, 50 }, 1.0, 120, 15, image1x, &l) == 1);
    CHECK(px_eq(l.sample, 43, 43, 15, 15));

    CHECK(snap_loupe_compute((SnapPoint){ 1, 1 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(px_eq(l.sample, 0, 0, 18, 18));
    cap = snap_loupe_capture_rect(&l, image2x);
    CHECK(px_eq(cap, 0, 0, 31, 31));
    CHECK(rect_eq(snap_unit_rect(l.sample, cap), 0, 0, 18.0 / 31, 18.0 / 31));

    CHECK(snap_loupe_compute((SnapPoint){ 2000, 2000 }, 2.0, 120, 15, image2x, &l) == 1);
    CHECK(px_eq(l.sample, 2864, 1784, 16, 16));
    cap = snap_loupe_capture_rect(&l, image2x);
    CHECK(px_eq(cap, 2849, 1769, 31, 31));
    CHECK(rect_eq(snap_unit_rect(l.sample, cap), 15.0 / 31, 15.0 / 31, 16.0 / 31, 16.0 / 31));

    /* Display smaller than the span: capture is the whole display. */
    SnapPixelRect tiny = { 0, 0, 10, 8 };
    CHECK(snap_loupe_compute((SnapPoint){ 2, 2 }, 2.0, 120, 15, tiny, &l) == 1);
    CHECK(px_eq(snap_loupe_capture_rect(&l, tiny), 0, 0, 10, 8));

    /* Empty outer: zero size. */
    SnapRect u = snap_unit_rect((SnapPixelRect){ 0, 0, 5, 5 }, empty);
    CHECK(u.w == 0 && u.h == 0);

    return TEST_RESULT();
}
