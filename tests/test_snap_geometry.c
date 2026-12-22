// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_geometry.h"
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
    SnapPoint a = { 100, 80 }, b = { 40, 20 };
    /* Reverse drag normalizes to a positive rect. */
    CHECK(rect_eq(snap_rect_from_drag(a, b, 0), 40, 20, 60, 60));
    SnapPoint c = { 10, 10 }, d = { 50, 30 };
    CHECK(rect_eq(snap_rect_from_drag(c, d, 0), 10, 10, 40, 20));
    /* Square lock: side = shorter edge, anchored at start, toward the pointer. */
    CHECK(rect_eq(snap_rect_from_drag(c, d, 1), 10, 10, 20, 20));
    SnapPoint e = { 50, 50 }, f = { 20, 0 };
    CHECK(rect_eq(snap_rect_from_drag(e, f, 1), 20, 20, 30, 30));
    /* No movement → empty. */
    CHECK(rect_eq(snap_rect_from_drag(c, c, 0), 10, 10, 0, 0));

    /* Clamp to display bounds. */
    SnapRect bounds = { 0, 0, 100, 100 };
    SnapRect over = { -10, -10, 50, 50 };
    CHECK(rect_eq(snap_rect_clamp(over, bounds), 0, 0, 40, 40));
    SnapRect edge = { 90, 95, 30, 30 };
    CHECK(rect_eq(snap_rect_clamp(edge, bounds), 90, 95, 10, 5));
    SnapRect outside = { 200, 200, 10, 10 };
    SnapRect clamped = snap_rect_clamp(outside, bounds);
    CHECK(clamped.w == 0 || clamped.h == 0);

    /* Points → pixels, rounding outward. */
    SnapRect frac = { 10.2, 20.7, 5.5, 3.1 };
    CHECK(px_eq(snap_rect_to_pixels(frac, 1.0), 10, 20, 6, 4));
    SnapRect whole = { 10, 20, 5, 3 };
    CHECK(px_eq(snap_rect_to_pixels(whole, 2.0), 20, 40, 10, 6));
    SnapRect quarter = { 0.25, 0, 1, 1 };
    CHECK(px_eq(snap_rect_to_pixels(quarter, 2.0), 0, 0, 3, 2));
    SnapRect odd = { 1, 1, 2, 2 };
    CHECK(px_eq(snap_rect_to_pixels(odd, 1.5), 1, 1, 4, 4));
    /* Floating noise (0.1 + 0.2) must not grow the rect by a pixel. */
    SnapRect noisy = { 0.1, 0.2, 0.2, 0.1 };
    CHECK(px_eq(snap_rect_to_pixels(noisy, 10.0), 1, 2, 2, 1));

    /* Validity: at least 1 x 1 pixel. */
    SnapPixelRect thin = { 0, 0, 0, 5 };
    SnapPixelRect one = { 3, 3, 1, 1 };
    CHECK(snap_pixel_rect_is_valid(thin) == 0);
    CHECK(snap_pixel_rect_is_valid(one) == 1);
    CHECK(snap_pixel_rect_is_valid(snap_rect_to_pixels(clamped, 2.0)) == 0);

    /* AppKit (global, bottom-left) → display-local top-left. */
    SnapRect main_frame = { 0, 0, 1440, 900 };
    SnapPoint p = snap_point_from_bottom_left((SnapPoint){ 100, 800 }, main_frame);
    CHECK_NEAR(p.x, 100, 1e-9);
    CHECK_NEAR(p.y, 100, 1e-9);
    SnapRect side = { 1440, -200, 1920, 1080 };
    SnapPoint q = snap_point_from_bottom_left((SnapPoint){ 1500, 780 }, side);
    CHECK_NEAR(q.x, 60, 1e-9);
    CHECK_NEAR(q.y, 100, 1e-9);

    /* Live-capture region: clamped, pixel-aligned, source in points. */
    SnapRect src;
    SnapPixelRect px;
    SnapRect sel = { 10.3, 20.2, 5.5, 3.1 };
    CHECK(snap_capture_rect_for(sel, bounds, 2.0, &src, &px) == 1);
    CHECK(px_eq(px, 20, 40, 12, 7));
    CHECK(rect_eq(src, 10, 20, 6, 3.5));
    SnapRect spill = { 90, 90, 30, 30 };
    CHECK(snap_capture_rect_for(spill, bounds, 1.0, &src, &px) == 1);
    CHECK(px_eq(px, 90, 90, 10, 10));
    CHECK(rect_eq(src, 90, 90, 10, 10));
    CHECK(snap_capture_rect_for(outside, bounds, 2.0, &src, &px) == 0);
    SnapRect tiny = { 5, 5, 0, 0 };
    CHECK(snap_capture_rect_for(tiny, bounds, 2.0, NULL, NULL) == 0);

    return TEST_RESULT();
}
