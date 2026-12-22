# Changelog — TMT Cal

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.

## [Unreleased]

## [1.5.0] - 2026-12-22

### Added
- Its own logo and app icon (a calendar page with a crescent moon).
- Windows: today's day number is drawn in the tray icon (white on a red page, readable on light and dark taskbars). "Solar and lunar date" shows the lunar day with the lunar month under it on icons of 24 pixels and more, "Lunar date" the lunar day, "Solar date" the solar day, "Icon only" the app icon. It follows midnight, clock and time zone changes; the tooltip keeps the full date.

## [1.4.10] - 2026-12-17

## [1.4.9] - 2026-11-17

## [1.4.8] - 2026-11-16

### Fixed
- Windows: the date refreshes as soon as the system clock or time zone changes, not only at the next midnight.
- Windows: a tooltip too long for the tray is cut on a word or line boundary, never inside a character.

## [1.4.7] - 2026-11-11

## [1.4.6] - 2026-10-17

## [1.4.5] - 2026-10-17

## [1.4.4] - 2026-10-17

## [1.4.3] - 2026-10-17

## [1.4.2] - 2026-10-17

## [1.4.1] - 2026-10-17

## [1.4.0] - 2026-10-15

## [1.3.0] - 2026-10-15

### Added
- Windows: TMT Cal tray app with the lunar date and can-chi year in the tray tooltip, a month calendar popup with holidays, day details and a solar/lunar converter, and the status format and time settings. This was written without a Windows toolchain and has not been compiled or run on Windows.

## [1.2.0] - 2026-10-14

## [1.1.9] - 2026-10-14

## [1.1.8] - 2026-10-14

## [1.1.7] - 2026-10-09

## [1.1.6] - 2026-10-01

## [1.1.5] - 2026-10-01

## [1.1.4] - 2026-10-01

## [1.1.3] - 2026-10-01

## [1.1.2] - 2026-09-30

## [1.1.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.1.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.0.0] - 2026-09-30

### Added

- TMT Cal shows today's solar and Vietnamese lunar date in the menu bar (four formats, optional
  time). Click for a month calendar with the lunar day under each date, today, mùng 1, rằm and
  holidays highlighted; day details with can chi, solar term and auspicious hours; a solar↔lunar
  converter. Works fully offline.
