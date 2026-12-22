// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_dib_windows.h"
#include "test_util.h"

static const uint8_t *px(const SnapImage *im, uint32_t x, uint32_t y)
{
    return im->bgra + ((size_t)y * im->width + x) * 4;
}

int main(void)
{
    SnapImage *in = snap_dib_image_new(200, 100), *out, *tiny;
    SnapReceiptLayout l;
    uint32_t cx, cy, mid;

    CHECK(in != NULL);
    if (!in)
        return 1;
    /* One colour everywhere, alpha 0 as a GDI capture leaves it, and one marked pixel. */
    for (uint32_t i = 0; i < 200u * 100u; i++) {
        in->bgra[i * 4] = 30; in->bgra[i * 4 + 1] = 20; in->bgra[i * 4 + 2] = 10; in->bgra[i * 4 + 3] = 0;
    }
    in->bgra[0] = 1; in->bgra[1] = 2; in->bgra[2] = 3;

    CHECK(snap_receipt_layout(200, 100, &l) == 1);
    out = snap_image_receipt(in);
    CHECK(out != NULL);
    if (!out)
        return 1;
    CHECK(out->width == l.canvas_w && out->height == l.canvas_h);
    cx = (uint32_t)l.content_x;
    cy = (uint32_t)l.content_y;
    mid = cx + 100;

    /* The margin's corner is the plain background, opaque. */
    CHECK(px(out, 0, 0)[0] == 241 && px(out, 0, 0)[1] == 237 && px(out, 0, 0)[2] == 236 && px(out, 0, 0)[3] == 255);
    /* The image lands on whole pixels, unchanged. */
    CHECK(px(out, cx, cy)[0] == 1 && px(out, cx, cy)[1] == 2 && px(out, cx, cy)[2] == 3);
    CHECK(px(out, mid, cy + 50)[0] == 30 && px(out, mid, cy + 50)[1] == 20 && px(out, mid, cy + 50)[2] == 10);
    CHECK(px(out, cx + 199, cy + 99)[0] == 30 && px(out, cx + 199, cy + 99)[3] == 255);
    /* Plain white paper between the teeth and the image, above and below. */
    CHECK(px(out, mid, cy - 1)[0] == 255 && px(out, mid, cy - 1)[1] == 255 && px(out, mid, cy - 1)[2] == 255);
    CHECK(px(out, mid, cy + 100)[0] == 255 && px(out, mid, cy + 100)[2] == 255);
    /* Torn edge: under a tip (the middle of a tooth) the top row is paper, on a tooth boundary
     * (a valley) it is not. */
    {
        uint32_t tip = (uint32_t)(l.paper_x + l.tooth_w * 0.5), valley = (uint32_t)(l.paper_x + l.tooth_w);
        uint32_t row = (uint32_t)l.paper_y + 1;
        CHECK(px(out, tip, row)[1] > 250);
        CHECK(px(out, valley, row)[1] < 245);
        row = (uint32_t)(l.paper_y + l.paper_h) - 2;
        CHECK(px(out, tip, row)[1] > 250);
        CHECK(px(out, valley, row)[1] < 245);
    }
    /* The shadow darkens the margin just below the paper and fades out at the canvas edge. */
    {
        uint32_t below = (uint32_t)(l.paper_y + l.paper_h) + 1;
        CHECK(px(out, mid, below)[1] < 237 - 8);
        CHECK(px(out, mid, out->height - 1)[1] >= 237 - 6);
        CHECK(px(out, 0, out->height / 2)[1] >= 237 - 6);
        /* Thrown downwards: darker below the paper than above it. */
        CHECK(px(out, mid, below)[1] < px(out, mid, (uint32_t)l.paper_y - 2)[1]);
    }
    snap_image_release(out);

    /* Too small to carry teeth, and NULL. */
    tiny = snap_dib_image_new(8, 8);
    CHECK(tiny != NULL);
    CHECK(snap_image_receipt(tiny) == NULL);
    CHECK(snap_image_receipt(NULL) == NULL);
    snap_image_release(tiny);
    snap_image_release(in);
    return TEST_RESULT();
}
