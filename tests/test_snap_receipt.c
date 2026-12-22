// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_output.h"
#include "snap_receipt.h"
#include "test_util.h"

#include <stdlib.h>

static void check_outline(const SnapReceiptLayout *l)
{
    size_t count = snap_receipt_outline_count(l);
    CHECK(count == 2u * (2u * l->teeth + 1u));
    SnapPoint *pts = malloc(count * sizeof(*pts));
    CHECK(pts != NULL);
    if (!pts)
        return;
    CHECK(snap_receipt_outline(l, pts, count - 1) == 0);   /* too small */
    CHECK(snap_receipt_outline(l, pts, count) == count);
    double x0 = l->paper_x, x1 = l->paper_x + l->paper_w;
    double y0 = l->paper_y, y1 = l->paper_y + l->paper_h;
    size_t half = count / 2;
    /* Top edge: starts at the left valley, ends at the right one, tips on y0. */
    CHECK_NEAR(pts[0].x, x0, 1e-9);
    CHECK_NEAR(pts[0].y, y0 + l->tooth_d, 1e-9);
    CHECK_NEAR(pts[1].y, y0, 1e-9);
    CHECK_NEAR(pts[half - 1].x, x1, 1e-9);
    CHECK_NEAR(pts[half - 1].y, y0 + l->tooth_d, 1e-9);
    /* Bottom edge comes back right to left, tips on y1. */
    CHECK_NEAR(pts[half].x, x1, 1e-9);
    CHECK_NEAR(pts[half].y, y1 - l->tooth_d, 1e-9);
    CHECK_NEAR(pts[half + 1].y, y1, 1e-9);
    CHECK_NEAR(pts[count - 1].x, x0, 1e-9);
    CHECK_NEAR(pts[count - 1].y, y1 - l->tooth_d, 1e-9);
    /* Every point inside the paper box, x never going back on an edge. */
    for (size_t i = 0; i < count; i++) {
        CHECK(pts[i].x >= x0 - 1e-9 && pts[i].x <= x1 + 1e-9);
        CHECK(pts[i].y >= y0 - 1e-9 && pts[i].y <= y1 + 1e-9);
        if (i > 0 && i < half)
            CHECK(pts[i].x > pts[i - 1].x);
        if (i > half)
            CHECK(pts[i].x < pts[i - 1].x);
    }
    free(pts);
}

int main(void)
{
    SnapReceiptLayout l;

    /* A 560 pt bill rendered at 2x. */
    CHECK(snap_receipt_layout(1120, 1500, &l) == 1);
    CHECK(l.teeth == 32);
    CHECK_NEAR(l.tooth_w, 35.0, 1e-9);
    CHECK_NEAR(l.tooth_d, 17.5, 1e-9);
    CHECK_NEAR(l.paper_w, 1120.0, 1e-9);
    /* The image sits on plain paper below the teeth, nothing cut off. */
    CHECK(l.content_y >= l.paper_y + l.tooth_d);
    CHECK(l.content_y + 1500 <= l.paper_y + l.paper_h - l.tooth_d + 1e-9);
    CHECK_NEAR(l.content_x, l.paper_x, 1e-9);
    /* Margin all round, wide enough for the shadow. */
    CHECK(l.paper_x >= l.shadow_blur + l.shadow_dy);
    CHECK(l.canvas_w == (uint32_t)(l.paper_w + 2 * l.paper_x));
    CHECK(l.canvas_h >= (uint32_t)(l.paper_y + l.paper_h + l.paper_x - 1));
    check_outline(&l);

    /* The same bill at 1x looks the same: every size halves. */
    SnapReceiptLayout half;
    CHECK(snap_receipt_layout(560, 750, &half) == 1);
    CHECK(half.teeth == l.teeth);
    CHECK_NEAR(half.tooth_w * 2, l.tooth_w, 1e-9);
    CHECK_NEAR(half.paper_x * 2, l.paper_x, 1.0);
    check_outline(&half);

    /* Narrow image: fewer, never tiny, teeth; at least 4. */
    CHECK(snap_receipt_layout(100, 100, &l) == 1);
    CHECK(l.teeth == 12);
    CHECK(l.tooth_w >= 8.0);
    check_outline(&l);
    CHECK(snap_receipt_layout(16, 16, &l) == 1);
    CHECK(l.teeth == 4);
    check_outline(&l);

    /* A width that is no multiple of the teeth: the image still sits on whole pixels (no resampling). */
    CHECK(snap_receipt_layout(1000, 777, &l) == 1);
    CHECK(l.content_x == floor(l.content_x) && l.content_y == floor(l.content_y));
    CHECK(l.paper_h == floor(l.paper_h));
    CHECK(l.tooth_w != floor(l.tooth_w));
    CHECK(l.content_y >= l.paper_y + l.tooth_d);
    check_outline(&l);

    /* Area cap: a long thin strip within the side limit but above the pixel budget. */
    CHECK(snap_receipt_layout(20000, 20000, &l) == 0);
    CHECK(snap_receipt_layout(9000, 9000, &l) == 1);

    /* Rejected sizes. */
    CHECK(snap_receipt_layout(15, 100, &l) == 0);
    CHECK(snap_receipt_layout(100, 15, &l) == 0);
    CHECK(snap_receipt_layout(100, 100, NULL) == 0);
    CHECK(snap_receipt_layout(SNAP_OUTPUT_MAX_SIDE, 100, &l) == 0);
    CHECK(snap_receipt_layout(100, SNAP_OUTPUT_MAX_SIDE, &l) == 0);
    CHECK(snap_receipt_outline_count(NULL) == 0);
    SnapPoint p[4];
    CHECK(snap_receipt_outline(NULL, p, 4) == 0);

    /* Colours: opaque neutral background and paper, a light shadow. */
    SnapReceiptColor bg = snap_receipt_background(), paper = snap_receipt_paper(), shadow = snap_receipt_shadow();
    CHECK(bg.a == 1.0 && paper.a == 1.0);
    CHECK(bg.r < paper.r && bg.r > 0.8);
    CHECK(shadow.a > 0.0 && shadow.a < 0.5);
    return TEST_RESULT();
}
