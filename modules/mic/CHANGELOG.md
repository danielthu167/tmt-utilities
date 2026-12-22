# Changelog — TMT Mic

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.50.0] - 2026-12-22

### Added
- Windows: tells the Hub whether the microphone is muted, so the Hub can show it on its own icon.
- Windows: the shortcut can be chosen in the tray menu (Ctrl+Alt+M, Ctrl+Shift+M or Win+Alt+M) and is remembered.

### Changed
- Windows: a shortcut another program already uses is reported in the tray menu and the tooltip instead of a dialog at start.

## [1.49.9] - 2026-12-17

## [1.49.8] - 2026-11-17

## [1.49.7] - 2026-11-16

### Added
- Windows: Ctrl+Alt+M mutes and unmutes the microphones.
- Windows: the tray icon shows a red dot while the microphones are muted.
- Windows: only real microphones are muted; virtual inputs (audio cables, mixers) are left alone.

### Fixed
- Windows: quitting no longer leaves microphones muted: Mic undoes its own mute on quit (Unmute on quit, on by default) and gives volume-only microphones their level back.

## [1.49.6] - 2026-11-11

### Fixed
- Windows: define the audio interface identifiers needed by the microphone controller.

## [1.49.5] - 2026-10-17

## [1.49.4] - 2026-10-17

## [1.49.3] - 2026-10-17

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

## [1.49.0] - 2026-10-17

- Add the Windows microphone backend and tray controller.

## [1.48.0] - 2026-10-15

## [1.47.0] - 2026-10-15

## [1.46.0] - 2026-10-14

## [1.45.9] - 2026-10-14

## [1.45.8] - 2026-10-14

## [1.45.7] - 2026-10-09

## [1.45.6] - 2026-10-01

## [1.45.5] - 2026-10-01

## [1.45.4] - 2026-10-01

## [1.45.3] - 2026-10-01

## [1.45.2] - 2026-09-30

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
