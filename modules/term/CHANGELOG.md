# Changelog — TMT Term

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.52.0] - 2026-12-22

### Added
- Windows: SSH sessions to saved hosts. A host list and editor (name, group, host, port, user,
  password / key file / agent, optional jump host); the list is stored under the app's own folder
  in `%LOCALAPPDATA%`, protected with DPAPI. Sessions run the Windows OpenSSH client
  (`System32\OpenSSH\ssh.exe`, by full path) on ConPTY with the app's own `known_hosts`; the
  app says so when the client is not installed.
- Windows: passwords and key passphrases can be saved in Windows Credential Manager. `ssh` asks
  through the app itself (its askpass mode, over a named pipe only your account can open), so a
  secret is never on a command line or in an environment variable. A saved secret is offered only
  to the prompt of its own host and stored only after `ssh` accepted it. Host key questions show
  in a window where Cancel is the default.
- Windows: SFTP file browser for a saved host (tray menu "Files (SFTP)" or the Files button of
  the host list): this PC and the server side by side, upload and download of files and folders
  with progress, Cancel, and a replace / keep question. Links and special files are skipped, and
  so are server names Windows cannot use as they are.
- Windows serial: text, hex and mixed views, timestamps at the start of each line, a send box
  (text with the chosen line ending, or hex bytes) with Up / Down history kept in memory, four
  macros, and a live plot of the numbers in each received line.

### Fixed
- macOS SSH: endless fast output (`yes`, a long log) no longer freezes the app; Ctrl-C and Close get through.
- macOS SSH: host keys are stored in the app's own `known_hosts`. The path was cut at the space of "Application Support", so they went to `~/Library/Application`; that file is copied once.
- macOS SSH: with a jump host, a target host name holding a quote is refused.
- macOS SFTP: a file or folder the server stores under a decomposed Unicode name can be opened and downloaded.
- macOS SFTP: two remote names that differ only by case no longer replace each other inside one downloaded folder.
- macOS serial: non-ASCII text cut by a delivery boundary no longer shows as garbage.
- Windows: cmd and PowerShell are started by full path, never from the app's or the current folder.
- Windows: pasted text cannot end bracketed paste early, and emoji paste correctly.
- Windows SSH: a host name may hold only letters, digits, `.`, `-`, `_` and `:`. With a jump host
  the target's name is part of a command line `cmd.exe` runs, so anything else is refused.
- Windows SSH: a password or passphrase is saved only after `ssh` really accepted it (the file
  browser's server answered; a terminal session ended normally or stayed connected for 20 s
  without asking again), never when the answer came too late to be sent. A saved one the server
  asks for again is deleted instead of being offered on every connect. A prompt nobody answers
  in time closes.
- Windows SSH: no saved password is offered when a jump host could show a prompt that looks
  like the target's (same host name, same first 30 bytes of the user name).
- Windows SSH: changing a saved host's address, port, user, sign-in method or key file deletes
  the saved secret that no longer belongs to it.
- Windows SSH: prompts work when the app was started from a `subst` or mapped drive.
- Windows SSH: the one-time prompt token is wiped from memory once `ssh` has started.
- Windows SFTP: an upload that replaces a server file is written under a temporary name and
  renamed when complete, so Cancel or a dropped connection leaves the old file whole. If an
  unfinished file stays on the server, the status line says so.
- Windows SFTP: a server name shaped like a Windows short name (`PASSWO~1.KDB`) is skipped, and
  an existing local file or folder is only replaced or merged under its real name.
- Windows SFTP: Cancel during a folder scan reports "cancelled", not "connection lost", and a
  Cancel that comes after its transfer ended no longer closes the session.
- Windows SFTP: one path too long for Windows skips that file; the rest of the download goes on.

## [1.51.5] - 2026-12-17

## [1.51.4] - 2026-11-17

## [1.51.3] - 2026-11-16

### Added
- macOS: Term explains why it asks for Local Network access (SSH and SFTP to hosts on your
  local network).
- Windows: serial windows get Clear (Ctrl+Shift+K) and Log to File (Ctrl+Shift+L) in the window
  menu; the log keeps the raw received bytes.
- Windows: Ctrl/Shift/Alt with the arrows, Home, End, Insert, Delete, Page Up/Down and F1-F12 send
  the xterm modifier sequences; Alt+arrows and F10 reach the terminal (Alt+F4 still closes).
- Windows: the terminal font follows the window's monitor DPI and rescales when it moves.

### Fixed
- Windows: output no longer drops the selection while it stays highlighted, so right-click on a
  streaming serial port copies instead of pasting into the device.
- Windows: a scrolled-back view stays on the same lines while output arrives (no torn rows).
- Windows: Backspace sends DEL (0x7f) like macOS; Ctrl+Backspace sends BS.
- Windows: a big paste to a slow serial port is sent whole instead of being cut after a few writes.
- Windows: serial open errors carry the serial window title.

## [1.51.2] - 2026-11-11

### Fixed
- Windows: use matching integer types when clipping terminal paint rows.
- Windows: the terminal window shows the app icon (it pointed at the manifest resource).

## [1.51.1] - 2026-10-17

## [1.51.0] - 2026-10-17

### Added
- Windows backends: ConPTY pseudo console and `CreateProcess` pipe processes (inside a Job Object),
  and Win32 serial ports with hot-plug detection.

## [1.50.4] - 2026-10-17

## [1.50.3] - 2026-10-17

## [1.50.2] - 2026-10-17

## [1.50.1] - 2026-10-17

## [1.50.0] - 2026-10-15

## [1.49.0] - 2026-10-15

## [1.48.0] - 2026-10-14

## [1.47.9] - 2026-10-14

## [1.47.8] - 2026-10-14

## [1.47.7] - 2026-10-09

## [1.47.6] - 2026-10-01

## [1.47.5] - 2026-10-01

## [1.47.4] - 2026-10-01

## [1.47.3] - 2026-10-01

## [1.47.2] - 2026-09-30

## [1.47.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.47.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.46.0] - 2026-09-30

## [1.45.0] - 2026-09-30

## [1.44.0] - 2026-09-30

### Added

- SFTP file browser: right-click an SSH host › Open SFTP opens a tab with this Mac on the left and
  the server on the right. Upload and download files and folders with the buttons or by dragging
  between the panes, from Finder to the server or from the server to Finder, with progress,
  Cancel and the reason of any failure per transfer. It uses the host's saved password or key,
  jump host and known_hosts, and the system `/usr/bin/ssh` with its SFTP subsystem.

## [1.43.5] - 2026-09-30

## [1.43.4] - 2026-09-30

## [1.43.3] - 2026-09-30

## [1.43.2] - 2026-09-29

## [1.43.1] - 2026-09-29

## [1.43.0] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
