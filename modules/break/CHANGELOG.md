# Changelog — TMT Break

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.

## [Unreleased]

## [1.6.0] - 2026-12-22

### Added
- Its own logo and app icon (a cup with rising steam).
- Windows: a due break waits while the screen is presented or shared, as far as Windows reports it: Presentation Settings are on, or the session is remotely controlled. Windows has no documented way to tell that another app captures the screen, so a plain screen share in a call is still covered only by the camera/microphone and fullscreen rules.

### Changed
- Windows: the break screen redraws only the card, not the whole monitor, ten times a second.

## [1.5.10] - 2026-12-17

## [1.5.9] - 2026-11-17

## [1.5.8] - 2026-11-16

### Added
- Windows: the tray icon shows an orange dot while a break is due, like the tinted macOS icon.

## [1.5.7] - 2026-11-11

### Fixed
- Windows: the eye-rest seconds on the break screen are localized (en/vi) instead of a hardcoded "s".

## [1.5.6] - 2026-10-17

## [1.5.5] - 2026-10-17

## [1.5.4] - 2026-10-17

## [1.5.3] - 2026-10-17

## [1.5.2] - 2026-10-17

## [1.5.1] - 2026-10-17

## [1.5.0] - 2026-10-15

## [1.4.0] - 2026-10-15

### Added
- Windows: TMT Break tray app with the break timer, a tier label in the tray tooltip, a banner, a dimmed overlay (Break Now / Snooze / Skip), the break screen on every monitor with a keyboard lock (Alt+Tab, Win keys and similar are blocked while it is open), settings in the registry and break music. Screen sharing does not hold a break on Windows (no reliable signal). This was written without a Windows toolchain and has not been compiled or run on Windows.

## [1.3.0] - 2026-10-14

## [1.2.10] - 2026-10-14

### Changed
- Cmd+Tab and the Dock are blocked during the break screen and restored afterwards.

## [1.2.9] - 2026-10-14

### Fixed
- The break overlay and break screen now centre their card on the display that holds the mouse
  cursor, cover every display on every Space, and share one window level (screen saver level).
- Both are rebuilt after the Mac wakes from sleep.

## [1.2.8] - 2026-10-14

## [1.2.7] - 2026-10-09

## [1.2.6] - 2026-10-01

## [1.2.5] - 2026-10-01

## [1.2.4] - 2026-10-01

## [1.2.3] - 2026-10-01

## [1.2.2] - 2026-09-30

## [1.2.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.2.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.1.0] - 2026-09-30

## [1.0.0] - 2026-09-30

### Added

- TMT Break reminds you to stand up and rest after long focused work. It counts real active
  time (5 minutes without keyboard or mouse count as a break), then nudges in three calm
  steps: the menu bar icon turns orange, a soft banner, then a dimmed screen with Break Now,
  Snooze 5 min and Skip. Reminders wait while a camera or microphone is on, while the screen
  is shared or recorded and while an app is fullscreen. The break screen has a countdown, a
  breathing guide, the 20-20-20 eye rest and a stretch tip, and can open your own music.
  Today's worked time and breaks taken are in the app.
