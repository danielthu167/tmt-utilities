// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_size.h"

static uint32_t even_floor(uint64_t v)
{
    v &= ~(uint64_t)1u;
    return v < 2u ? 2u : (uint32_t)v;
}

RecSize rec_fit_size(uint32_t width, uint32_t height, uint32_t max_side)
{
    RecSize out = { 0, 0 };
    uint64_t w = width, h = height;
    if (width == 0 || height == 0 || max_side == 0)
        return out;
    if (w > max_side || h > max_side) {
        if (w >= h) {
            h = h * max_side / w;
            w = max_side;
        } else {
            w = w * max_side / h;
            h = max_side;
        }
    }
    out.width = even_floor(w);
    out.height = even_floor(h);
    return out;
}
