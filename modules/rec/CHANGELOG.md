# Changelog — TMT Rec

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.52.0] - 2026-12-22

### Added
- Windows: record any screen (the one under the pointer), a single window or a dragged area, picked with Snap's overlay; a red frame marks the recorded area and stays out of the video.
- Windows: system audio (WASAPI loopback) and an optional microphone, mixed into one AAC track in the MP4 and aligned with the picture; switches in the panel and the tray menu, remembered.
- Windows: start panel (Screen / Window / Area, sound switches, Record), a 3-2-1 countdown on the recorded screen (Esc cancels), 30 or 60 fps, pointer on or off, and the saved file shown in Explorer when done.
- Windows: the recording does not start without enough free disk space and stops and saves itself before the disk fills up.
- Windows: R in TMT Wave's fullscreen view starts a recording of that screen at once (no panel, no countdown, system audio on, microphone off) and stops it again. Rec accepts the request only while the foreground window belongs to the installed TMT Wave, and only for the monitor that window is on; the rules are portable C99 with unit tests.

### Changed
- Windows: the start shortcut is Ctrl+Alt+5 (or Ctrl+Alt+R, or off) and opens the panel; Ctrl+Alt+E stops a recording. A shortcut another program already uses is reported in the tray menu instead of a dialog.

### Fixed
- macOS: a failed write (disk full, encoder error) stops the recording with a message at once instead of counting on with nothing saved.
- Windows: a recording ended by a late error keeps the part recorded so far.
- Windows: recordings reach the chosen 30 or 60 fps. Reading the screen with GDI took about 50 ms a frame at 1920 × 1080, so every recording had about 20 pictures a second; the screen is now read through DXGI Desktop Duplication (GDI remains the fallback for a rotated monitor or an area across two monitors).
- Listing windows could hang on two stacked 1-point-wide windows of one app.
- Windows: a recording started from TMT Wave stops and is saved when Wave is gone (crashed or ended) instead of running on.
- Windows: a recording started from TMT Wave no longer shows a message box, which waited unseen behind Wave's fullscreen view.
- Windows: after the fast screen capture was lost (a UAC prompt, a display mode change) and one reopen failed, it is tried again every few seconds instead of staying on the slow path for the rest of the recording.

## [1.51.1] - 2026-12-17

## [1.51.0] - 2026-11-17

## [1.50.5] - 2026-11-16

### Added
- Windows: Ctrl+Alt+R starts and stops a recording from anywhere (shown next to the menu row; the menu still works when another app owns the shortcut).
- Windows: the tray icon shows a red dot during the countdown and the recording.
- Windows: a Format submenu (HEVC / H.264) when the PC has an HEVC encoder, remembered across launches; H.264 stays the default and is used when HEVC cannot start.

### Fixed
- Windows: recording no longer allocates a new frame buffer 30 times a second; a few frame samples are reused once the encoder releases them.
- Windows: starting a recording waits at most 10 seconds for the encoder instead of freezing the tray indefinitely, and says so when it times out.

## [1.50.4] - 2026-11-11

## [1.50.3] - 2026-11-11

## [1.50.2] - 2026-10-17

### Added
- Windows: Rec records the primary display to an H.264 MP4 (Media Foundation, no audio) with a countdown, an elapsed-time tooltip and a recording folder setting.

## [1.50.1] - 2026-10-17

## [1.50.0] - 2026-10-17

## [1.49.3] - 2026-10-17

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

## [1.49.0] - 2026-10-15

## [1.48.0] - 2026-10-15

## [1.47.0] - 2026-10-14

## [1.46.9] - 2026-10-14

## [1.46.8] - 2026-10-14

## [1.46.7] - 2026-10-09

## [1.46.6] - 2026-10-01

### Fixed

- Screen Recording: Open System Settings in the permission alert lists the app again after its entry was removed (a reset or reinstall), so it can be turned on instead of asking forever.

## [1.46.5] - 2026-10-01

## [1.46.4] - 2026-10-01

## [1.46.3] - 2026-10-01

## [1.46.2] - 2026-09-30

### Fixed

- Screen Recording: macOS asks the first time, our explanation after that (no longer both at once). The microphone-off message has a button to the Microphone settings.

## [1.46.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.46.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.45.0] - 2026-09-30

## [1.44.0] - 2026-09-30

## [1.43.8] - 2026-09-30

## [1.43.7] - 2026-09-30

## [1.43.6] - 2026-09-30

## [1.43.5] - 2026-09-30

## [1.43.4] - 2026-09-29

## [1.43.3] - 2026-09-29

## [1.43.2] - 2026-09-29

## [1.43.1] - 2026-09-29

## [1.43.0] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
