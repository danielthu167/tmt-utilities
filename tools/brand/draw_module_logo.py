#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
"""Draw the TMT Break and TMT Cal logos in the look of the other app logos.

Usage: python3 tools/brand/draw_module_logo.py [break|cal]...   (default: both)
Output: assets/brand/images/<module>/tmt-<module>-logo.png and .jpg
Then run make_app_icon.py --module <module> (and again with --windows).
Requires Pillow (dev-only; not a runtime dependency).
"""
from __future__ import annotations

import pathlib
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parents[2]
SIZE = 1254           # same pixel size as the other app logos
SS = 2                # supersampling
UNITS = 320.0         # drawing coordinates: the icon body is 320 x 320
MARGIN = 0.09         # transparent border around the body
PX = SIZE * SS
SCALE = PX * (1 - 2 * MARGIN) / UNITS
OFF = PX * MARGIN

CYAN, AZURE, BLUE = (52, 240, 255), (18, 160, 255), (10, 70, 235)
NAVY_TOP, NAVY = (4, 56, 138), (2, 22, 66)


def pt(x: float, y: float) -> tuple[float, float]:
    return OFF + x * SCALE, OFF + y * SCALE


def box(x0: float, y0: float, x1: float, y1: float) -> tuple[float, float, float, float]:
    return (*pt(x0, y0), *pt(x1, y1))


def empty() -> Image.Image:
    return Image.new("L", (PX, PX), 0)


def soften(mask: Image.Image, radius: float) -> Image.Image:
    """Round every corner of a hard mask: blur, then a steep threshold."""
    return mask.filter(ImageFilter.GaussianBlur(radius * SCALE)).point(
        lambda v: max(0, min(255, (v - 128) * 12 + 128)))


def poly(*points: tuple[float, float], radius: float = 3.5) -> Image.Image:
    mask = empty()
    ImageDraw.Draw(mask).polygon([pt(*p) for p in points], fill=255)
    return soften(mask, radius)


def rrect(x0: float, y0: float, x1: float, y1: float, r: float) -> Image.Image:
    mask = empty()
    ImageDraw.Draw(mask).rounded_rectangle(box(x0, y0, x1, y1), radius=r * SCALE, fill=255)
    return mask


def ellipse(cx: float, cy: float, r: float) -> Image.Image:
    mask = empty()
    ImageDraw.Draw(mask).ellipse(box(cx - r, cy - r, cx + r, cy + r), fill=255)
    return mask


def union(*masks: Image.Image) -> Image.Image:
    out = masks[0]
    for m in masks[1:]:
        out = ImageChops.lighter(out, m)
    return out


def grow(mask: Image.Image, by: float) -> Image.Image:
    """The mask widened by about `by` units: the dark gap around a symbol."""
    return mask.filter(ImageFilter.GaussianBlur(by * SCALE)).point(lambda v: min(255, v * 14))


def ramp(stops: list[tuple[float, tuple[int, int, int]]], y0: float, y1: float) -> Image.Image:
    """Vertical gradient between two unit heights, over the whole canvas."""
    strip = Image.new("RGB", (1, PX))
    top, bottom = OFF + y0 * SCALE, OFF + y1 * SCALE
    for y in range(PX):
        t = max(0.0, min(1.0, (y - top) / (bottom - top)))
        for (a, ca), (b, cb) in zip(stops, stops[1:]):
            if t <= b:
                k = (t - a) / (b - a)
                strip.putpixel((0, y), tuple(round(p + (q - p) * k) for p, q in zip(ca, cb)))
                break
    return strip.resize((PX, PX))


def paint(img: Image.Image, mask: Image.Image, y0: float, y1: float, stops=None) -> None:
    """A lit shape: soft shadow, gradient fill, bright upper edge."""
    shadow = ImageChops.offset(mask, 0, round(3 * SCALE)).filter(ImageFilter.GaussianBlur(4 * SCALE))
    img.paste((0, 8, 34), (0, 0), shadow.point(lambda v: v * 6 // 10))
    img.paste(ramp(stops or [(0, CYAN), (0.55, AZURE), (1, BLUE)], y0, y1), (0, 0), mask)
    edge = ImageChops.subtract(mask, ImageChops.offset(mask, 0, round(1.3 * SCALE)))
    img.paste((150, 250, 255), (0, 0), edge.point(lambda v: v // 2))


def frame(img: Image.Image, gap: Image.Image) -> None:
    """The shared mark: the two arms and the side blocks, cut away around the symbol."""
    def cut(mask: Image.Image) -> Image.Image:
        return ImageChops.subtract(mask, gap)

    def mirror(points):
        return [(UNITS - x, y) for x, y in points]

    arm = [(71, 142), (117, 168), (119, 212), (154, 238), (154, 288), (71, 238)]
    upper = [(35, 107), (62, 121), (62, 154), (35, 140)]
    lower = [(37, 157), (60, 169), (60, 199), (37, 187)]
    for side in (lambda p: p, mirror):
        paint(img, cut(poly(*side(arm), radius=5)), 142, 290)
        paint(img, cut(poly(*side(upper))), 105, 175)
        paint(img, cut(poly(*side(lower))), 130, 200, [(0, AZURE), (1, BLUE)])


def draw_break(img: Image.Image) -> None:
    """A cup with rising steam: time to rest."""
    cup = poly((97, 96), (207, 96), (207, 152), (180, 180), (124, 180), (97, 152), radius=6)
    ring = ImageChops.subtract(rrect(186, 106, 240, 158, 24), rrect(199, 119, 227, 145, 13))
    saucer = rrect(88, 188, 216, 200, 6)
    steam = empty()
    d = ImageDraw.Draw(steam)
    for x, y0, y1 in ((126, 46, 84), (152, 34, 84), (178, 46, 84)):
        pts = []
        for i in range(61):
            t = i / 60
            wave = 6 * (1 if t < 0.5 else -1) * (1 - abs(4 * (t % 0.5) - 1) ** 2)
            pts.append(pt(x + wave, y0 + (y1 - y0) * t))
        for p in pts:
            r = 4.4 * SCALE
            d.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=255)
    frame(img, grow(union(cup, ring, saucer), 5))
    paint(img, steam, 30, 110, [(0, CYAN), (1, AZURE)])
    paint(img, union(cup, ring), 92, 200)
    paint(img, saucer, 180, 215, [(0, CYAN), (1, AZURE)])


def draw_cal(img: Image.Image) -> None:
    """A calendar page with the crescent moon of the lunar date."""
    page = rrect(94, 50, 226, 184, 17)
    window = rrect(106, 88, 214, 172, 9)
    rings = union(rrect(120, 36, 133, 66, 6.5), rrect(187, 36, 200, 66, 6.5))
    ring_gap = union(rrect(115.5, 32, 137.5, 71, 11), rrect(182.5, 32, 204.5, 71, 11))
    moon = ImageChops.subtract(ellipse(155, 130, 31), ellipse(170, 121, 27))
    star = ellipse(184, 118, 5.5)
    frame(img, grow(page, 5))
    paint(img, ImageChops.subtract(ImageChops.subtract(page, window), ring_gap), 45, 215)
    paint(img, rings, 34, 90, [(0, CYAN), (1, AZURE)])
    paint(img, union(moon, star), 96, 190, [(0, CYAN), (1, AZURE)])


DRAW = {"break": draw_break, "cal": draw_cal}


def render(name: str) -> Image.Image:
    body = rrect(0, 0, UNITS, UNITS, UNITS * 0.25)
    img = ramp([(0, NAVY_TOP), (0.3, NAVY), (1, (2, 17, 52))], 0, UNITS)
    rim = ImageChops.subtract(body, rrect(1.6, 1.6, UNITS - 1.6, UNITS - 1.6, UNITS * 0.245))
    img.paste((8, 66, 190), (0, 0), rim.filter(ImageFilter.GaussianBlur(1.2 * SCALE)))
    DRAW[name](img)
    img = img.convert("RGBA")
    img.putalpha(body)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def main() -> None:
    names = sys.argv[1:] or list(DRAW)
    for name in names:
        if name not in DRAW:
            raise SystemExit(f"unknown module {name}; one of: {' '.join(DRAW)}")
        logo = render(name)
        out = ROOT / "assets/brand/images" / name
        out.mkdir(parents=True, exist_ok=True)
        logo.save(out / f"tmt-{name}-logo.png", optimize=True)
        flat = Image.new("RGB", logo.size, "white")
        flat.paste(logo, (0, 0), logo)
        flat.save(out / f"tmt-{name}-logo.jpg", quality=92)
        print(f"wrote {out}")


if __name__ == "__main__":
    main()
