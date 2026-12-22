// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "vt_utf8.h"
#include <stddef.h>

#define VT_REPLACEMENT 0xFFFDu

typedef struct { uint32_t lo, hi; } VtRange;

/* Combining / zero-width ranges (width 0). */
static const VtRange VT_COMBINING[] = {
    {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD}, {0x0610, 0x061A},
    {0x064B, 0x065F}, {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x200B, 0x200F},
    {0x20D0, 0x20FF}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F},
};

/* East Asian Wide / Fullwidth + emoji ranges (width 2). */
static const VtRange VT_WIDE[] = {
    {0x1100, 0x115F}, {0x2E80, 0x303E}, {0x3041, 0x33FF}, {0x3400, 0x4DBF},
    {0x4E00, 0x9FFF}, {0xA000, 0xA4CF}, {0xAC00, 0xD7A3}, {0xF900, 0xFAFF},
    {0xFE30, 0xFE4F}, {0xFF00, 0xFF60}, {0xFFE0, 0xFFE6}, {0x1F300, 0x1F64F},
    {0x1F900, 0x1F9FF}, {0x20000, 0x2FFFD}, {0x30000, 0x3FFFD},
};

static int vt_range_lookup(const VtRange *table, size_t count, uint32_t cp)
{
    size_t lo = 0;
    size_t hi = count;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < table[mid].lo) {
            hi = mid;
        } else if (cp > table[mid].hi) {
            lo = mid + 1;
        } else {
            return 1;
        }
    }
    return 0;
}

/* Minimum codepoint value for a sequence that started with `need` continuation
 * bytes (1 => 2-byte seq, 2 => 3-byte seq, 3 => 4-byte seq); used for the
 * overlong check once a sequence completes. */
static uint32_t vt_min_for_len(int start_need)
{
    switch (start_need) {
        case 1: return 0x80;
        case 2: return 0x800;
        case 3: return 0x10000;
        default: return 0;
    }
}

void vt_utf8_reset(VtUtf8 *d)
{
    d->cp = 0;
    d->need = 0;
}

int vt_utf8_feed(VtUtf8 *d, unsigned char b, uint32_t out[2])
{
    if (d->need == 0) {
        if (b < 0x80) {
            out[0] = b;
            return 1;
        }
        /* The sequence length (2/3/4 bytes) is stashed in the top 3 bits of
         * cp (marker = original `need`), since the struct has no spare
         * field; the accumulator itself never needs more than 21 bits. */
        if (b >= 0xC2 && b <= 0xDF) {
            d->cp = ((uint32_t)1 << 29) | (uint32_t)(b & 0x1F);
            d->need = 1;
            return 0;
        }
        if (b >= 0xE0 && b <= 0xEF) {
            d->cp = ((uint32_t)2 << 29) | (uint32_t)(b & 0x0F);
            d->need = 2;
            return 0;
        }
        if (b >= 0xF0 && b <= 0xF4) {
            d->cp = ((uint32_t)3 << 29) | (uint32_t)(b & 0x07);
            d->need = 3;
            return 0;
        }
        /* Continuation byte with no lead, or an always-invalid byte
         * (0x80..0xC1, 0xF5..0xFF). */
        out[0] = VT_REPLACEMENT;
        return 1;
    }

    /* Mid-sequence: expecting a continuation byte. */
    if (b < 0x80 || b > 0xBF) {
        /* Broken sequence: the pending bytes decode to a replacement
         * character. The offending byte was not a continuation byte, so it
         * did not belong to the aborted sequence; go idle and re-feed it as
         * a fresh byte, which may complete a codepoint of its own. */
        uint32_t inner[2];
        int inner_n;

        d->need = 0;
        d->cp = 0;
        out[0] = VT_REPLACEMENT;
        inner_n = vt_utf8_feed(d, b, inner);
        if (inner_n > 0) {
            out[1] = inner[0];
            return 2;
        }
        return 1;
    }

    {
        uint32_t marker = d->cp >> 29;
        uint32_t value = (d->cp & 0x1FFFFFFFu) << 6 | (uint32_t)(b & 0x3F);
        d->cp = (marker << 29) | value;
    }
    d->need--;
    if (d->need > 0) {
        return 0;
    }

    {
        uint32_t marker = d->cp >> 29;
        uint32_t cp = d->cp & 0x1FFFFFFFu;
        d->cp = 0;
        if (cp < vt_min_for_len((int)marker) ||
            (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp > 0x10FFFF) {
            out[0] = VT_REPLACEMENT;
        } else {
            out[0] = cp;
        }
        return 1;
    }
}

int vt_wcwidth(uint32_t cp)
{
    if (cp <= 0x1F || (cp >= 0x7F && cp <= 0x9F)) {
        return -1;
    }
    if (vt_range_lookup(VT_COMBINING, sizeof(VT_COMBINING) / sizeof(VT_COMBINING[0]), cp)) {
        return 0;
    }
    if (vt_range_lookup(VT_WIDE, sizeof(VT_WIDE) / sizeof(VT_WIDE[0]), cp)) {
        return 2;
    }
    return 1;
}
