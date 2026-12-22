# Changelog — TMT Snap

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.51.0] - 2026-12-22

### Added
- Windows: the area picker works on a frozen screen: the screen is captured when the shortcut fires and the picture is cut from it, so what is highlighted is exactly what is saved. A magnifier with the pointer's pixel position and a size readout follow the pointer.
- Windows: `"TMT Snap.exe" receipt [--in FILE] [--out FILE] [--copy]` and `help`, with the same receipt frame as on macOS. Without `--in` it reads the clipboard image; it prints the saved path.
- Windows: the `tmt-snap://receipt` link (beta: `tmt-snap-beta://receipt`), registered for the current user when Snap starts. It frames the clipboard image, saves it and copies it back; it takes no data from the link, runs at most once per 2 seconds and refuses images above 100 megapixels.
- Windows: the menu offers the shortcut pairs (Ctrl+Alt+S / Ctrl+Alt+F, Ctrl+Alt+4 / Ctrl+Alt+3, Ctrl+Shift+S / Ctrl+Shift+F), the output size (native, 1×, 2×), where to save (Desktop or Pictures) and a switch to turn Snap off.

### Changed
- Windows: the full-screen shortcut is Ctrl+Alt+F (was Ctrl+Alt+D), the letter the macOS app uses.
- Windows: pictures are saved to the Desktop by default, as on macOS (was Pictures; choose it again under "Save to").
- Windows: when another program owns a shortcut, Snap says so once after starting instead of holding up the start, and keeps working from its menu.

### Fixed
- Picking a window could hang on two stacked 1-point-wide windows of one app.
- Windows: saving a PNG writes a temporary file and puts it in place only when complete. A failed save no longer deletes a file that was already there (`receipt --out <existing file>`).

## [1.50.1] - 2026-12-17

## [1.50.0] - 2026-11-17

### Added
- macOS: `TMT Snap receipt [--in FILE] [--out FILE] [--copy]` frames an image (a bill, a quote) as a receipt: torn zig-zag top and bottom edges, a soft shadow and a neutral margin. Without `--in` it reads the clipboard image; it prints the saved path. `tools/cli/tmt` wraps it as `tmt snap receipt …`.
- macOS: the `tmt-snap://receipt` link (beta: `tmt-snap-beta://receipt`) frames the clipboard image, saves it to the Desktop and copies it back, so a web page can hand Snap a picture. Opening Snap through the link shows no settings window. A page opening the link again and again gets one picture per 2 seconds and at most one error alert; images above 100 megapixels are refused.

## [1.49.5] - 2026-11-16

### Added
- Windows: hold Shift while dragging to select a square.
- Windows: a capture plays the system sound.

### Fixed
- Windows: a picked window is captured on its own, without the windows covering it (the highlighted screen area is the fallback).
- Windows: clicks and drags that start inside the highlight reach the overlay instead of the window under it, and the overlay no longer flickers or leaks a brush per capture.
- Windows: when the PNG cannot be saved the capture still goes to the clipboard, and a message says so.
- Windows: file names use the app language ("Screenshot … at …" / "Ảnh chụp màn hình … lúc …").
- Windows: a copied capture puts only the image on the clipboard (PNG and bitmap, no file), so it pastes as an image in browsers and web pages.

## [1.49.4] - 2026-11-11

### Fixed
- macOS: a copied capture puts only the image on the clipboard (no file link), so it pastes into Chrome and Google Translate; with TMT Clip running, Photos and Finder still get the file.

## [1.49.3] - 2026-11-11

### Fixed
- macOS: a copied capture pastes as an image in Chrome and web pages such as Google Translate (the file link moved to a second clipboard item).

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

## [1.49.0] - 2026-10-17

### Added
- Windows: Snap app that captures an area, a screen or a window to a PNG and the clipboard (Ctrl+Alt+S, Ctrl+Alt+D).

## [1.48.3] - 2026-10-17

## [1.48.2] - 2026-10-17

## [1.48.1] - 2026-10-17

## [1.48.0] - 2026-10-15

## [1.47.0] - 2026-10-15

## [1.46.0] - 2026-10-14

## [1.45.9] - 2026-10-14

## [1.45.8] - 2026-10-14

## [1.45.7] - 2026-10-09

## [1.45.6] - 2026-10-01

### Fixed

- Screen Recording: Open System Settings in the permission alert lists the app again after its entry was removed (a reset or reinstall), so it can be turned on instead of asking forever.

## [1.45.5] - 2026-10-01

## [1.45.4] - 2026-10-01

## [1.45.3] - 2026-10-01

## [1.45.2] - 2026-09-30

### Fixed

- The first shortcut press without Screen Recording no longer does nothing: macOS asks the first time, then every blocked capture explains it with a button to the settings page. Live selection without Accessibility asks macOS first, then explains on every capture.

## [1.45.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.45.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.44.0] - 2026-09-30

## [1.43.0] - 2026-09-30

## [1.42.11] - 2026-09-30

## [1.42.10] - 2026-09-30

## [1.42.9] - 2026-09-30

## [1.42.8] - 2026-09-30

## [1.42.7] - 2026-09-29

### Fixed

- Picking an app drawn as several windows (Chrome's tab bar and toolbar over the page) now
  highlights and captures the whole window, and the capture matches the highlighted frame.

- Asking for Screen Recording shows one dialog, not the system's and Snap's at once.

### Changed

- Hovering any bar at the top of a window (tabs, toolbar, bookmarks bar) picks the whole window.
- Hovering the menu bar or the desktop highlights the whole display, which a click captures.

## [1.42.6] - 2026-09-29

## [1.42.5] - 2026-09-29

### Fixed

- A capture copied to the clipboard now pastes into Photos and Finder too (the saved file is
  copied along with the image).

## [1.42.4] - 2026-09-29

## [1.42.3] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
