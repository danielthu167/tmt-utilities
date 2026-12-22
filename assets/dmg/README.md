# DMG window assets

Used by `cmake --build build --target release` (see `cmake/release.cmake`).

- `background.tiff` — 660×460 window background (1x + 2x), rendered by `make_background.m`.
- `<module>/background.tiff` — optional per-product background (same geometry), rendered with
  `make-dmg-background <1x> <2x> <Product> "<TAGLINE>"`; `release` uses it for that product
  (e.g. `pulse/` → "TMT Pulse · SYSTEM MONITOR").
- `<module>/DS_Store` — optional per-product layout for a volume named `TMT <Module>`
  (`tools/dmg/make-ds-store.sh <module>`). When present, that product's DMG volume and window
  title become `TMT <Module>`; otherwise it uses the shared layout and `TMT Utilities`.
- `DS_Store` — Finder layout of the mounted volume: icon view, no toolbar/status bar,
  128 px icons, app at (170, 200), `Applications` at (490, 200), background =
  `.background/background.tiff`. Positions are stored for every product bundle name
  (`TMT Utilities`, `TMT Pulse`, …, each with its ` Beta` variant). It points at the background
  through the volume name, so every product's DMG volume is named `TMT Utilities`.

## Regenerate

1. Change and render the background (commands at the top of `make_background.m`).
2. Eject any mounted `TMT Utilities` volume, then run `tools/dmg/make-ds-store.sh`. It builds the
   layout image at `/tmp/tmt-dmg` (Finder stores that path in `DS_Store`, so it must not contain
   a user name), applies the view options and positions above through Finder, and copies the
   result here. The first run asks to let the terminal control Finder.
3. `ctest -R check_dmg_assets` fails if `DS_Store` still leaks a local path.

Keep the geometry in `make_background.m`, `make-ds-store.sh` and the positions above in sync.

## Debug symbols

Release builds keep debug info only in `build/symbols/*.dSYM`, zipped to
`release/symbols/` next to the DMG and never inside it. Source paths in it are rewritten to
`.` (source root) and `build` (build dir); to symbolicate, point lldb at a checkout of the
release tag: `settings set target.source-map . <checkout>`.
