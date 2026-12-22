#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
"""Generate macOS and Windows app icons from the brand logos.

Usage: python3 tools/brand/make_app_icon.py [--module <name>]
       python3 tools/brand/make_app_icon.py --windows [--module <name>]
Input : assets/brand/tmt-utilities-logo.png (mark + wordmark on white), or
        assets/brand/images/<name>/tmt-<name>-logo.png (module icon on transparency or on black)
Output: macOS (default; iconutil when present, else Pillow's .icns writer): assets/icons/macos/AppIcon.icns and AppIcon-1024.png,
        or the same two files in assets/icons/macos/<name>/ (cmake/products.cmake picks them).
        Windows (--windows, any OS): assets/icons/windows/hub/app.ico for the master mark, or
        assets/icons/windows/<name>/app.ico; cmake/windows_products.cmake picks it, falling
        back to the Hub's. The .ico files are not tracked: generate them before a Windows
        build. Example, every Windows icon:
          python3 tools/brand/make_app_icon.py --windows
          for m in pulse clip snap sweep mic cam wave rec term break cal; do
            python3 tools/brand/make_app_icon.py --windows --module $m; done

Steps: crop the icon body, place it on a 1024 canvas at Apple's icon grid size (824 px body,
100 px margin) and build every iconset size with iconutil. The master mark is cut out of the
wordmark logo and given transparent rounded corners; a module logo already has them.
Windows icons use the body without Apple's margin (tray icons are 16-32 px) and store each
size of WINDOWS_ICO_SIZES as a PNG-compressed entry (Windows Vista+).
Requires Pillow (dev-only; not a runtime dependency).
"""
from __future__ import annotations

import io
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = ROOT / "assets/brand/tmt-utilities-logo.png"
OUT_DIR = ROOT / "assets/icons/macos"
WIN_OUT_DIR = ROOT / "assets/icons/windows"
WINDOWS_ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 256)   # 100-250 % DPI tray/taskbar/Explorer

CANVAS = 1024
BODY = 824            # Apple macOS icon grid: icon body inside a 1024 canvas
CORNER_RATIO = 0.25   # >= the source mark's own rounding, so no white corners leak
WHITE_THRESHOLD = 235
ALPHA_THRESHOLD = 16  # module logos: rounded icon on transparency with a soft glow/shadow
BLACK_THRESHOLD = 12  # opaque module logos on black: darker pixels become transparent


def find_mark_bbox(img: Image.Image) -> tuple[int, int, int, int]:
    """Bounding box of non-white pixels in the upper part (above the wordmark)."""
    w, h = img.size
    gray = img.convert("L")
    # The wordmark starts well below the vertical middle; the mark ends above it.
    upper = gray.crop((0, 0, w, int(h * 0.70)))
    mask = upper.point(lambda v: 255 if v < WHITE_THRESHOLD else 0)
    bbox = mask.getbbox()
    if not bbox:
        raise SystemExit("could not find the logo mark")
    return bbox


def rounded_mask(size: int, radius: int) -> Image.Image:
    # Draw at 4x and downsample for smooth anti-aliased corners.
    big = Image.new("L", (size * 4, size * 4), 0)
    ImageDraw.Draw(big).rounded_rectangle((0, 0, size * 4 - 1, size * 4 - 1), radius=radius * 4, fill=255)
    return big.resize((size, size), Image.LANCZOS)


def rounded_mask_for(alpha: Image.Image) -> Image.Image:
    """Full-size mask keeping the icon body (bright-edged rounded square) fully opaque."""
    bbox = alpha.point(lambda v: 255 if v > 200 else 0).getbbox()
    mask = Image.new("L", alpha.size, 0)
    if bbox:
        left, top, right, bottom = bbox
        side = min(right - left, bottom - top)
        mask.paste(rounded_mask(side, int(side * CORNER_RATIO)), (left, top))
    return mask


def on_canvas(body: Image.Image) -> Image.Image:
    canvas = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    offset = (CANVAS - BODY) // 2
    canvas.paste(body, (offset, offset), body)
    return canvas


def build_master() -> Image.Image:
    img = Image.open(SOURCE).convert("RGB")
    left, top, right, bottom = find_mark_bbox(img)
    side = max(right - left, bottom - top)
    # Inset slightly so no white halo from the source's anti-aliased edge survives.
    inset = max(4, side // 70)
    cx, cy = (left + right) // 2, (top + bottom) // 2
    half = side // 2 - inset
    mark = img.crop((cx - half, cy - half, cx + half, cy + half)).resize((BODY, BODY), Image.LANCZOS)

    body = mark.convert("RGBA")
    body.putalpha(rounded_mask(BODY, int(BODY * CORNER_RATIO)))
    return on_canvas(body)


def build_module(name: str) -> Image.Image:
    """Module logos are already app icons on transparency: crop to the opaque rounded body
    (ignoring the faint glow) and place it on the same grid as the master icon."""
    source = ROOT / f"assets/brand/images/{name}/tmt-{name}-logo.png"
    if not source.exists():
        raise SystemExit(f"missing {source}")
    img = Image.open(source).convert("RGBA")
    if "A" not in Image.open(source).getbands():
        # Opaque logo on black: alpha from brightness, so the glow fades out instead of a black ring.
        rgb = img.convert("RGB")
        alpha = rgb.convert("L").point(lambda v: 0 if v < BLACK_THRESHOLD else min(255, (v - BLACK_THRESHOLD) * 6))
        img.putalpha(ImageChops.lighter(alpha, rounded_mask_for(alpha)))
    bbox = img.getchannel("A").point(lambda v: 255 if v > ALPHA_THRESHOLD else 0).getbbox()
    if not bbox:
        raise SystemExit(f"{source} is fully transparent")
    left, top, right, bottom = bbox
    half = max(right - left, bottom - top) // 2
    cx, cy = (left + right) // 2, (top + bottom) // 2
    body = img.crop((cx - half, cy - half, cx + half, cy + half)).resize((BODY, BODY), Image.LANCZOS)
    return on_canvas(body)


def write_icon(master: Image.Image, out_dir: pathlib.Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    master.save(out_dir / "AppIcon-1024.png")

    with tempfile.TemporaryDirectory() as tmp:
        iconset = pathlib.Path(tmp) / "AppIcon.iconset"
        iconset.mkdir()
        for base in (16, 32, 128, 256, 512):
            master.resize((base, base), Image.LANCZOS).save(iconset / f"icon_{base}x{base}.png")
            master.resize((base * 2, base * 2), Image.LANCZOS).save(iconset / f"icon_{base}x{base}@2x.png")
        if shutil.which("iconutil"):
            subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o", str(out_dir / "AppIcon.icns")], check=True)
        else:
            master.save(out_dir / "AppIcon.icns", format="ICNS")

    print(f"wrote {out_dir / 'AppIcon.icns'} and {out_dir / 'AppIcon-1024.png'}")


def ico_bytes(body: Image.Image, sizes: tuple[int, ...] = WINDOWS_ICO_SIZES) -> bytes:
    """A multi-size .ico (ICONDIR + one PNG entry per size, smallest first)."""
    blobs = []
    for size in sizes:
        if not 1 <= size <= 256:
            raise ValueError(f"ico size {size} out of range")
        out = io.BytesIO()
        body.resize((size, size), Image.LANCZOS).save(out, format="PNG")
        blobs.append((size, out.getvalue()))
    header = struct.pack("<HHH", 0, 1, len(blobs))   # reserved, type 1 = icon, count
    offset = len(header) + 16 * len(blobs)
    entries = b""
    for size, data in blobs:
        dim = 0 if size == 256 else size              # 0 means 256 in ICONDIRENTRY
        entries += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return header + entries + b"".join(data for _, data in blobs)


def write_windows_icon(master: Image.Image, out_dir: pathlib.Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    margin = (CANVAS - BODY) // 2
    body = master.crop((margin, margin, margin + BODY, margin + BODY))
    path = out_dir / "app.ico"
    path.write_bytes(ico_bytes(body))
    print(f"wrote {path}")


def main() -> None:
    args = sys.argv[1:]
    windows = "--windows" in args
    if windows:
        args.remove("--windows")
    if len(args) == 2 and args[0] == "--module":
        master, name = build_module(args[1]), args[1]
    elif not args:
        master, name = build_master(), None
    else:
        raise SystemExit("usage: make_app_icon.py [--windows] [--module <name>]")
    if windows:
        write_windows_icon(master, WIN_OUT_DIR / (name or "hub"))
    else:
        write_icon(master, OUT_DIR / name if name else OUT_DIR)


if __name__ == "__main__":
    main()
