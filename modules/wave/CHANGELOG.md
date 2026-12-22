# Changelog — TMT Wave

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.50.0] - 2026-12-22

### Added
- Windows: the floating bass / mid / treble mini meter. It stays above other windows without
  taking the focus, can be dragged while sound plays (its place is remembered), lets clicks
  through while silent, and a double-click opens fullscreen. Ctrl+Alt+8 shows or hides it.
- Windows: the fullscreen visualizer (spectrum terrain, sparkles, colour effects) with the LED
  level meter, peak / RMS in dBFS, tempo with beat dots, output device and time. It opens on the
  monitor under the cursor with Ctrl+Alt+0 (or Ctrl+Alt+9, Ctrl+Alt+W, or off), follows the
  display refresh rate, and closes with Esc or a double-click; H hides the readouts.
- Windows: tray menu rows for Wave on/off, the mini meter, fullscreen, its shortcut, sparkles,
  the readouts and "move the mini meter back to the corner"; all of them are remembered.
- The visualizer scene (terrain, camera, sparkles, readout values) and the meter layout rules
  are portable C99 with unit tests.
- Windows: with TMT Rec installed, R in the fullscreen view records that screen with system
  audio through Rec (started first when it is not running) and R again stops it; closing the
  view ends the recording. A red "REC" badge with the recording time shows at the top and is
  kept out of the video, and the key hint mentions R only when Rec is installed.

### Changed
- Windows: audio is captured only while the mini meter or the fullscreen view shows it; the
  tooltip says "paused" otherwise.
- Windows: a shortcut another program already uses is reported in the tray menu and tooltip
  without a dialog; Wave keeps working from the tray.

### Fixed
- Windows: a recording started with R now ends whenever the fullscreen view goes away (Wave turned off, the audio watchdog giving up, Wave quitting), not only when the view is closed by hand.
- Windows: the recording badge shows what TMT Rec itself answers, not what a message claims.

## [1.49.9] - 2026-12-17

## [1.49.8] - 2026-11-17

## [1.49.7] - 2026-11-16

### Fixed
- Windows: Wave keeps running when audio capture cannot start at login; it shows "unavailable" and retries.
- Windows: reading the tray tooltip no longer drains capture from another thread.

## [1.49.6] - 2026-11-11

### Fixed
- Windows: include audio property-key declarations after their defining header.
- Windows: define the WASAPI interface identifiers used by audio capture.
- Windows: link the audio format GUID library used for sample detection.

## [1.49.5] - 2026-10-17

## [1.49.4] - 2026-10-17

## [1.49.3] - 2026-10-17

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

## [1.49.0] - 2026-10-17

- Add WASAPI loopback capture and the Windows Wave tray controller.

## [1.48.0] - 2026-10-15

## [1.47.0] - 2026-10-15

## [1.46.0] - 2026-10-14

## [1.45.9] - 2026-10-14

## [1.45.8] - 2026-10-14

## [1.45.7] - 2026-10-09

### Changed

- No functional change. Wave tried using the system's audio buffer size to stop the speakers crackling, but capture then stopped delivering audio, so that change was reverted.

## [1.45.6] - 2026-10-01

## [1.45.5] - 2026-10-01

## [1.45.4] - 2026-10-01

## [1.45.3] - 2026-10-01

## [1.45.2] - 2026-09-30

### Fixed

- The Wave shortcuts never do nothing: when Wave hears no sound because System Audio Recording is off (or kept for an earlier version), the shortcut retries and explains it with a button to the right settings page; the window shows the same with its button.
- The Wave shortcuts work with Wave off: pressing one turns Wave on and shows the meter or the fullscreen view.

## [1.45.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.45.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.44.0] - 2026-09-30

## [1.43.0] - 2026-09-30

## [1.42.9] - 2026-09-30

## [1.42.8] - 2026-09-30

## [1.42.7] - 2026-09-30

## [1.42.6] - 2026-09-30

## [1.42.5] - 2026-09-29

## [1.42.4] - 2026-09-29

## [1.42.3] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
