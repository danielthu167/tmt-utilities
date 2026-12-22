// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TrayIcons.h"

#include <cstdint>
#include <cstring>

namespace tmt {
namespace {

// Premultiplied BGRA for a solid colour at coverage `a` (0..255).
uint32_t Premultiplied(COLORREF c, unsigned a)
{
    unsigned r = GetRValue(c) * a / 255, g = GetGValue(c) * a / 255, b = GetBValue(c) * a / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

// `src` over `dst`, both premultiplied BGRA.
uint32_t Over(uint32_t src, uint32_t dst)
{
    unsigned sa = src >> 24, inv = 255 - sa;
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        unsigned s = (src >> shift) & 0xFF, d = (dst >> shift) & 0xFF;
        unsigned v = s + d * inv / 255;
        out |= (v > 255 ? 255u : v) << shift;
    }
    return out;
}

// Coverage (0..255) of a disc of radius r centred at (cx, cy) over pixel (x, y), 4x4 samples.
unsigned DiscCoverage(int x, int y, double cx, double cy, double r)
{
    int hits = 0;
    for (int sy = 0; sy < 4; sy++) {
        for (int sx = 0; sx < 4; sx++) {
            double px = x + (sx + 0.5) / 4.0 - cx, py = y + (sy + 0.5) / 4.0 - cy;
            if (px * px + py * py <= r * r)
                hits++;
        }
    }
    return static_cast<unsigned>(hits * 255 / 16);
}

} // namespace

HICON MakeBadgedIcon(HICON base, COLORREF dot)
{
    const IconDot one = { IconCorner::BottomRight, dot };
    return MakeDottedIcon(base, &one, 1);
}

HICON MakeDottedIcon(HICON base, const IconDot *dots, size_t count)
{
    if (!base || !dots || count == 0 || count > 2)
        return nullptr;
    ICONINFO info = {};
    if (!GetIconInfo(base, &info))
        return nullptr;
    BITMAP bm = {};
    GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bm), &bm);
    int w = bm.bmWidth, h = info.hbmColor ? bm.bmHeight : bm.bmHeight / 2;
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    if (w <= 0 || h <= 0)
        return nullptr;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!color || !bits) {
        if (color)
            DeleteObject(color);
        return nullptr;
    }
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, color);
    std::memset(bits, 0, static_cast<size_t>(w) * h * 4);
    DrawIconEx(dc, 0, 0, base, w, h, 0, nullptr, DI_NORMAL);
    GdiFlush();

    // One dot covers about 45% of the icon (two: 38% each); a white rim keeps it readable on
    // any taskbar colour.
    auto *px = static_cast<uint32_t *>(bits);
    for (size_t i = 0; i < count; i++) {
        double r = w * (count == 1 ? 0.225 : 0.19), rim = r + (w >= 24 ? 1.5 : 1.0);
        double cx = w - r - 0.5, cy = dots[i].corner == IconCorner::TopRight ? r + 0.5 : h - r - 0.5;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                unsigned outer = DiscCoverage(x, y, cx, cy, rim);
                if (!outer)
                    continue;
                uint32_t &p = px[static_cast<size_t>(y) * w + x];
                p = Over(Premultiplied(RGB(255, 255, 255), outer), p);
                if (unsigned inner = DiscCoverage(x, y, cx, cy, r))
                    p = Over(Premultiplied(dots[i].color, inner), p);
            }
        }
    }
    // DrawIconEx and the dot left premultiplied colour; an icon's colour bitmap is straight
    // alpha, so undo it or the anti-aliased edges come out dark.
    for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; i++) {
        uint32_t p = px[i];
        unsigned a = p >> 24;
        if (a == 0 || a == 255)
            continue;
        unsigned cr = ((p >> 16) & 0xFF) * 255 / a, cg = ((p >> 8) & 0xFF) * 255 / a, cb = (p & 0xFF) * 255 / a;
        px[i] = (a << 24) | ((cr > 255 ? 255u : cr) << 16) | ((cg > 255 ? 255u : cg) << 8) | (cb > 255 ? 255u : cb);
    }
    SelectObject(dc, old);
    DeleteDC(dc);

    HBITMAP mask = CreateBitmap(w, h, 1, 1, nullptr);   // alpha decides; the mask is ignored
    ICONINFO out = {};
    out.fIcon = TRUE;
    out.hbmColor = color;
    out.hbmMask = mask;
    HICON icon = mask ? CreateIconIndirect(&out) : nullptr;
    DeleteObject(color);
    if (mask)
        DeleteObject(mask);
    return icon;
}

HICON BadgeIcon::Get(HICON base, COLORREF dot)
{
    if (icon_ && base == base_ && dot == dot_)
        return icon_;
    Reset();
    icon_ = MakeBadgedIcon(base, dot);
    base_ = base;
    dot_ = dot;
    return icon_;
}

void BadgeIcon::Reset()
{
    if (icon_)
        DestroyIcon(icon_);
    icon_ = nullptr;
    base_ = nullptr;
}

} // namespace tmt
