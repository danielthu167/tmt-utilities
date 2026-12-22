# Changelog — TMT Sweep

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.51.0] - 2026-12-22

### Added
- Windows: a Sweep window (click the tray icon) with the installed programs from the Uninstall registry keys (name, publisher, version, size, icon), search, and drag-and-drop of an app or a shortcut.
- Windows: Uninstall starts the program's own registered uninstaller after a confirmation that shows the exact command line, waits for it and then lists what it left behind. Only a plain `.exe` given by its full path on this PC (never a command shell, a script host, `rundll32`, `regsvr32` or the like) or the Windows Installer for the program's product code is started, directly and without any name lookup; for anything else Windows Settings is offered instead.
- Windows: the leftovers checklist with sizes, Select all and a total: folders and files in AppData (Roaming, Local, LocalLow) and ProgramData, including inside the publisher's folder, Start Menu shortcuts, per-user registry keys under `HKCU\Software` and autostart (Run) entries. Rows named exactly like the program are ticked, related names are not, and nothing is ticked while the program is still installed.
- Windows: shortcuts and autostart entries are also listed by what they start (anything in the program's folder when that folder is named after it, otherwise only its own executable); these rows are never ticked, and a TMT app's autostart entry is never listed.
- Windows: registry keys and autostart entries are saved to a `.reg` file in Documents before they are deleted; without that copy they are kept.
- Windows: a portable app (no uninstall entry) can still be picked as a file. Nothing is ticked for it, not even its own folder, and rows named like an installed program are marked as shared.
- Windows: the removal question is a window of its own that lists every row; the removal runs in the background while the window shows "Removing…".

### Changed
- Windows: data named after another installed program whose name extends the chosen one's, Windows components and shared runtimes, and vendor folders shared by several programs are never listed; folders a runtime shares between versions (Python, npm, …) are listed but never ticked.
- Windows: rows named exactly like the program are not ticked when another installed program has the same name or one that extends it, compared without publisher, version, architecture and locale (Firefox next to Firefox Developer Edition, Acrobat next to Acrobat Reader).
- Windows: a program folder is not offered when it is or contains the profile, Desktop, Documents, Downloads, Pictures, Music, Videos or OneDrive folder (wherever they were moved to), and no row is offered that is, holds or lies in another installed program's folder. A data folder with an executable anywhere inside, or too large to look through, is offered only for the program it belongs to.
- Windows: right before removal the installed programs are read again; when the program was installed or uninstalled since the scan, or a ticked row now overlaps an installed program, nothing is removed and a new scan is asked for.
- Windows: registry links are never listed, saved or deleted; a key that cannot be read completely is kept; string values that a `.reg` file cannot hold as text are saved byte for byte.
- Windows: program icons are read in the background and only from fixed local drives (never a network path named by the registry); coming back to the window after an uninstaller only checks whether the program is still registered.

### Fixed
- macOS: data named after another installed app whose id extends the chosen app's (`com.vendor.app.pro` next to `com.vendor.app`) is no longer listed as a leftover.
- Windows: the question lists the folders that will be moved, and Windows asks before deleting for good what the Recycle Bin cannot hold.

## [1.50.3] - 2026-12-17

## [1.50.2] - 2026-11-17

## [1.50.1] - 2026-11-16

### Fixed
- macOS: App Store apps go to the Trash through Finder again (the delete request used the wrong
  event class), and Full Disk Access is detected on macOS versions without a per-user privacy
  database.

## [1.50.0] - 2026-11-16

### Added
- macOS: App Store and other apps you cannot rename go to the Trash through Finder, which asks
  for your password; Sweep asks once for permission to control Finder.
- macOS: app groups and the ids of embedded extensions and login items are read from the app's
  signature, so their Group Containers, Containers and Application Scripts folders are listed
  and ticked; a group another installed app uses stays unticked ("shared with …").
- macOS: apps with a network extension get a "VPN & network extensions" row and result note.
- macOS: before removing sandbox folders without Full Disk Access, Sweep warns and offers to
  open Full Disk Access or remove the rest.
- Windows: Sweep asks you to quit an app that is still running before removing its leftovers.

### Fixed
- macOS: the app is moved to the Trash first; when that fails nothing else is removed, and the
  result says "was not removed" / "was partly removed" with the cause of each failed item.
- Windows: the install folder of another app (per-user installs in %LOCALAPPDATA%) is no longer offered as a leftover.
- Windows: the tray stays responsive while Sweep measures leftover sizes.

## [1.49.7] - 2026-11-11

## [1.49.6] - 2026-10-17

### Added
- Windows: Sweep leftover scan (Choose app…, exact and prefix-separator name matches under %APPDATA%, %LOCALAPPDATA%, %PROGRAMDATA%, moved to the Recycle Bin after confirmation) and an Apps & features shortcut.

## [1.49.5] - 2026-10-17

## [1.49.4] - 2026-10-17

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

## [1.46.5] - 2026-10-01

## [1.46.4] - 2026-10-01

## [1.46.3] - 2026-10-01

## [1.46.2] - 2026-09-30

## [1.46.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.46.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.45.0] - 2026-09-30

## [1.44.0] - 2026-09-30

## [1.43.1] - 2026-09-30

## [1.43.0] - 2026-09-30

### Added

- Removing an app can now also clean up what it registered with macOS, in a new System
  permissions & registrations group: tick its privacy permissions to reset them; its background
  jobs in ~/Library/LaunchAgents are stopped before their files go to the Trash; keychain items
  you tick are deleted (never pre-selected, never by Select all). Items in /Library/LaunchAgents
  and /Library/LaunchDaemons need an administrator: Sweep shows them in Finder. Login items,
  notification and menu bar settings can only be removed in System Settings; Sweep opens the
  right pane.

## [1.42.7] - 2026-09-30

## [1.42.6] - 2026-09-30

## [1.42.5] - 2026-09-29

## [1.42.4] - 2026-09-29

## [1.42.3] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
