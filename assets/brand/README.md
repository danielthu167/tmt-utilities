# TMT Utilities — Brand

**TMT Utilities — One Core, Many Tools.**

The names and logos here are not covered by the Apache License; see [NOTICE](../../NOTICE).

## The logo

- **Centre block**: a stylised T + U (TMT, Utilities), drawn as a hub that the apps plug into.
- **Small blocks on the sides**: the module apps.
- **Dark blue and cyan**, readable on both macOS and Windows.
- It shows no single function (no CPU, no clipboard), so it stays valid as apps are added. An
  app's own logo belongs to this family and never replaces it.

## Files

| File | Use |
|---|---|
| `tmt-utilities-logo.png` / `.jpg` | Master logo (mark + wordmark, white background, 2508²) |
| `images/<module>/tmt-<module>-logo.png` | App logo, lossless; the source of the app icon |
| `images/<module>/tmt-<module>-logo.jpg` | App logo preview, white background |
| `../icons/macos/AppIcon.icns` | macOS app icon (generated) |
| `../icons/macos/AppIcon-1024.png` | 1024² copy of the app icon |

## App logos

Every app logo keeps the family look: a dark blue rounded square, cyan–blue geometric shapes and
the same depth and lighting. The central symbol shows what the app does. App logos are icons
only, with no wordmark.

| App | Symbol |
|---|---|
| Pulse | Pulse line and gauge |
| Clip | Stacked clipboard cards |
| Snap | Capture frame and focus point |
| Sweep | Sweep stroke over cleaned blocks |
| Term | Terminal window and serial connector |
| Mic | Studio microphone |
| Cam | Camera and aperture |
| Wave | Symmetric sound wave |
| Rec | Round record button in a capture ring |
| Break | Cup with rising steam |
| Cal | Calendar page with a crescent moon |

The Break and Cal logos are drawn by `tools/brand/draw_module_logo.py`.

### File rules

- Each logo has a `.png` (lossless source, keeps alpha) and a `.jpg` (preview, white background)
  of the same picture and size.
- Files live in `assets/brand/images/<module>/` under stable names without a version.
- No added text, watermark or device mockup.

## Regenerate the icons

Needs Python 3 with Pillow (developers only).

```sh
python3 tools/brand/make_app_icon.py                          # macOS, the Hub
python3 tools/brand/make_app_icon.py --module pulse           # macOS, one app
python3 tools/brand/make_app_icon.py --windows                # Windows, the Hub
python3 tools/brand/make_app_icon.py --windows --module pulse # Windows, one app
```

The macOS icons are tracked. The Windows `.ico` files are generated into
`assets/icons/windows/` and are not tracked.
