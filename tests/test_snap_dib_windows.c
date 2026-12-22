// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "snap_dib_windows.h"
#include "test_util.h"

static void set_px(SnapImage *im, uint32_t x, uint32_t y, uint8_t b, uint8_t g, uint8_t r)
{
    uint8_t *p = im->bgra + ((size_t)y * im->width + x) * 4;
    p[0] = b; p[1] = g; p[2] = r; p[3] = 0;
}

int main(void)
{
    SnapImage *im = snap_dib_image_new(4, 3), *c, *s;
    uint8_t dib[40 + 4 * 3 * 4];
    SnapPixelRect r;

    CHECK(im != NULL);
    CHECK(snap_dib_image_new(0, 5) == NULL);
    CHECK(snap_dib_image_new(SNAP_OUTPUT_MAX_SIDE + 1, 5) == NULL);
    CHECK(snap_image_width(im) == 4 && snap_image_height(im) == 3);
    set_px(im, 1, 0, 10, 20, 30);   /* top row */
    set_px(im, 2, 2, 1, 2, 3);      /* bottom row */

    /* DIB: header, bottom-up rows, alpha forced to 255. */
    CHECK(snap_dib_size(im) == sizeof(dib));
    CHECK(snap_dib_build(im, dib, sizeof(dib) - 1) == 0);
    CHECK(snap_dib_build(im, dib, sizeof(dib)) == sizeof(dib));
    CHECK(dib[0] == 40 && dib[4] == 4 && dib[8] == 3 && dib[12] == 1 && dib[14] == 32);
    CHECK(dib[40 + 2 * 16 + 4] == 10 && dib[40 + 2 * 16 + 6] == 30);   /* top row is stored last */
    CHECK(dib[40 + 2 * 4] == 1 && dib[40 + 3] == 255);                /* bottom row first */

    /* Crop clamps to the image and rejects empty or outside rects. */
    r = (SnapPixelRect){ 1, 0, 2, 2 };
    c = snap_image_crop(im, r);
    CHECK(c && c->width == 2 && c->height == 2 && c->bgra[0] == 10);
    snap_image_release(c);
    r = (SnapPixelRect){ -2, -2, 4, 4 };
    c = snap_image_crop(im, r);
    CHECK(c && c->width == 2 && c->height == 2);
    snap_image_release(c);
    r = (SnapPixelRect){ 4, 0, 2, 2 };
    CHECK(snap_image_crop(im, r) == NULL);
    r = (SnapPixelRect){ 0, 0, 0, 2 };
    CHECK(snap_image_crop(im, r) == NULL);

    /* Scale: size, identity, and a flat colour stays flat. */
    s = snap_image_scale(im, 4, 3);
    CHECK(s && s->bgra[(0 * 4 + 1) * 4] == 10);
    snap_image_release(s);
    snap_image_release(im);
    im = snap_dib_image_new(2, 2);
    for (uint32_t i = 0; i < 4; i++)
        set_px(im, i % 2, i / 2, 100, 100, 100);
    s = snap_image_scale(im, 7, 5);
    CHECK(s && s->width == 7 && s->height == 5);
    for (size_t i = 0; s && i < 35; i++)
        CHECK(s->bgra[i * 4] == 100);
    CHECK(snap_image_scale(im, 0, 5) == NULL);
    snap_image_release(s);
    snap_image_release(im);
    return g_test_failures ? 1 : 0;
}
