# Changelog — TMT Utilities

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Work-in-progress (beta channel) builds show `vX.Y.Z-beta`.
From 1.42.1 on this file covers the Hub (TMT Utilities); each module app has its own
`modules/<module>/CHANGELOG.md`.

## [Unreleased]

## [1.51.0] - 2026-12-22

### Added
- TMT Break and TMT Cal have their own logo and app icon, drawn by `tools/brand/draw_module_logo.py`. `make_app_icon.py` writes the macOS `.icns` itself where `iconutil` is missing.
- Windows Hub: its tray icon shows a red dot in the bottom-right corner while TMT Mic has the microphone muted and one in the top-right corner while TMT Cam sees a camera in use (the tooltip says which); the dot goes away when that app quits.
- Windows Hub: Reset to Defaults in the menu. After a confirmation it quits the running TMT apps of its channel, clears each app's settings key and Launch at Startup entry, and starts them again. Clip history, Break statistics, Pulse data usage and saved files are kept, as on macOS.
- Windows apps: the local link between the apps also carries Wave's "record this screen" request to Rec and Rec's answer. Rec acts on it only while the foreground window belongs to the installed TMT Wave of the same channel.
- README: what each Windows app does and how to build on Windows; SECURITY: what Clip stores, what Sweep removes for good, Term's host keys and serial history.

### Changed
- Windows apps: the C/C++ runtime is linked into the exe (no Visual C++ redistributable needed) and system DLLs load from System32 only.
- `check_public_hygiene` skips build folders and works in a tree downloaded without git.

### Fixed
- Snap core (also in Rec): listing windows could hang on two stacked 1-point-wide windows of one app.
- Clip core (also in the Hub build): an index that cannot be read is no longer treated as an empty history.
- Windows apps: the link between the apps no longer takes status from a message. A message only says which app to ask; the Hub (Mic / Cam dots, icon switches) and Wave (recording badge) then read the status from the link window of the installed exe, so another program cannot fake it with a message. Messages now wait in a queue inside the app; the wake-up message carries no pointer, so a stray or forged one cannot crash the app.
- Windows Hub: Reset to Defaults keeps TMT Term's serial macros, and can no longer hang on a registry error while it lists an app's settings.

### Removed
- Pulse core: the TMT cooling stand's Bluetooth wire format (`stand_link.h`).

## [1.50.7] - 2026-12-17

### Added
- Pulse core: wire format of the TMT cooling stand's Bluetooth link (`stand_link.h`); only TMT Pulse uses it.

## [1.50.6] - 2026-11-17

### Added
- macOS app shell: a module app can declare its own URL scheme and run a command line before it starts (TMT Snap's `receipt`, `tmt-snap://receipt`); links that arrive while the app is still starting run once it has started. Other apps are unchanged.

## [1.50.5] - 2026-11-16

### Added
- Windows: `cmake --install` puts each prod app in `%LOCALAPPDATA%\Programs\TMT Utilities` (one folder, so the Hub finds every app; beta builds are refused), and `tools/windows/install_apps.py` builds, tests and installs every app, then starts the Hub and the apps that were running (as the macOS release does).
- Windows apps: on first run "Launch at startup" follows the Hub defaults, as Open at Login does on macOS (on, except Sweep, Term and Cal).
- Windows: module apps follow the Hub default "Show icon" (only Pulse shows its tray icon, as on macOS); each running app's Hub submenu has a "Show icon in the notification area" switch, kept per app, and starting a running app again opens its menu (the way back to a hidden app).
- Windows host: module apps can show their state on the tray icon (a coloured dot on the app icon), and are told when the system clock or time zone changes.
- Windows Hub: each running app has an Open / Quit submenu (Open does what a click on that app's tray icon does), and every installed app shows its version.

### Changed
- macOS build: each app declares only its own privacy needs — Sweep gets the Apple Events entitlement and usage text (it asks Finder to trash apps it cannot rename), Term explains its Local Network use; System Settings can be opened on Privacy › Automation.
- Windows Hub: a running app is marked "running" instead of a checkmark, so its row no longer looks like a toggle.

### Fixed
- Windows apps: closing the hidden host window (Restart Manager, an installer) now quits the app instead of leaving it running with no tray icon and blocking a relaunch.
- Windows apps: "Launch at startup" is only checked when the entry starts this copy of the app (a moved app showed it on while nothing started).
- Windows apps: long menu rows (process or host names) no longer show garbled text.
- Windows build: clean MSVC `/W4` output (uninitialised Pulse process counters, const COM vtables, char literals); C4996 "use *_s" is off for the portable C core.

## [1.50.4] - 2026-11-11

### Fixed
- Windows Hub: use the correct registry flag when looking up installed TMT apps.
- Windows host: keep C/C++ string definitions out of the resource compiler.
- Windows resources: remove unsupported escaped quotes from Sweep strings.
- Windows apps: the tray icon now shows reliably — each app embeds its own icon (`make_app_icon.py --windows`), keeps a stable per-app/channel tray GUID, retries when the taskbar is not ready instead of exiting, and comes back after Explorer restarts (also when elevated); Term's window uses the app icon, Common Controls v6 is enabled, and Break's eye-rest seconds are localized.

## [1.50.3] - 2026-10-17

## [1.50.2] - 2026-10-17

## [1.50.1] - 2026-10-17

### Added
- Windows host: `clip` and `snap` build as their own apps (`TMT Clip.exe`, `TMT Snap.exe`).

## [1.50.0] - 2026-10-17

### Added
- Windows: `-DTMT_PRODUCT=hub` builds the Hub tray app. It lists every app of the Hub catalog for its channel, shows which are installed (exe beside the Hub or registered under App Paths) and running, opens them, and starts the background ones with Start All. Apps talk to the Hub through a `TMTHubLink` message-only window carrying `WM_COPYDATA` payloads encoded by the new portable `hub_wire` codec; the Hub checks the sender window and its process image before it trusts an announcement. Reset to Defaults is not offered yet. This was written without a Windows toolchain and has not been compiled or run on Windows.

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

## [1.49.0] - 2026-10-15

## [1.48.0] - 2026-10-15

### Changed
- Windows host: a left-click on the tray icon first asks the module (`OnTrayClick`) and opens the menu only when it does not handle it; a right-click always opens the menu. The supported Windows products are now Pulse, Break and Cal. This was written without a Windows toolchain and has not been compiled or run on Windows.

## [1.47.0] - 2026-10-14

### Changed

- Windows: the tray host is no longer Pulse-only. `-DTMT_PRODUCT=<module>` builds that module's own tray app through one shared host, with its own name, settings key and strings; a product with no Windows module code is refused at configure time with the list of supported products (only Pulse for now). Pulse becomes the first module controller. This was written without a Windows toolchain and has not been compiled or run on Windows.

## [1.46.9] - 2026-10-14

## [1.46.8] - 2026-10-14

### Changed

- Open at Login: the Hub, Pulse, Clip, Break, Snap, Rec, Mic, Cam and Wave now ask the system to add themselves to Open at Login on their first run, so no one has to add them by hand. This also happens on the first launch after updating. Beta builds never register, since they cannot run next to the prod app. Sweep, Term and Cal stay off by default. The default is set per app in `AppDefaults.plist`, and Reset to Defaults follows it.

## [1.46.7] - 2026-10-09

### Added

- Bundled defaults file (`resources/macos/AppDefaults.plist`) declares default enabled state, menu bar icon visibility, and common settings (such as Launch at Login) for all apps, preserving existing first-run and reset behaviors.

## [1.46.6] - 2026-10-01

### Fixed

- Screen Recording: Open System Settings in the permission alert lists the app again after its entry was removed (a reset or reinstall), so it can be turned on instead of asking forever.

## [1.46.5] - 2026-10-01

## [1.46.4] - 2026-10-01

## [1.46.3] - 2026-10-01

## [1.46.2] - 2026-09-30

### Fixed

- Permissions: the first time an app needs one, macOS asks; after that every blocked action explains what to turn on, with a button to the exact System Settings page and a hint for a permission macOS still holds for an earlier version.

## [1.46.1] - 2026-09-30

### Changed

- Only Pulse and the Hub show a menu bar icon by default (new install, Reset to Defaults); the Hub's icon switches start in that state.

## [1.46.0] - 2026-09-30

### Added

- Settings › General: Reset to Defaults clears the settings, Launch at Login and privacy permissions of every TMT app, as on a first install; user data (Clip history, Term hosts, macros and history, Break statistics) is kept.

## [1.45.0] - 2026-09-30

### Added

- The Hub lists TMT Cal, a new Vietnamese lunar calendar app. Module menu bar icons can show text.

## [1.44.0] - 2026-09-30

### Added

- The Hub lists TMT Break, a new app that reminds you to take breaks.

## [1.43.5] - 2026-09-30

### Changed

- The string tables every app carries, and the shared macOS app build file, gain the texts and
  sources of TMT Term's SFTP browser (English and Vietnamese); nothing changes in this app.

## [1.43.4] - 2026-09-30

### Changed

- Shared translations and the macOS build list carry Sweep's new cleanup strings and sources;
  the Hub itself is unchanged.

## [1.43.3] - 2026-09-30

### Fixed

- Quit & Reopen in System Settings › Privacy & Security (after turning a permission on or off)
  now brings the TMT app back, also when System Settings is closed right away; quitting
  any other way still just quits.

## [1.43.2] - 2026-09-30

### Added

- Texts for Clip's one-time Full Disk Access explanation (iPhone photos), in English and
  Vietnamese.

## [1.43.1] - 2026-09-29

### Fixed

- Global shortcuts keep working after an app restarts itself (language change or update):
  the new copy waits for the old one to quit before taking them.

## [1.43.0] - 2026-09-29

### Fixed

- After a language change whose restart was cancelled, a later quit no longer starts the app
  again.
- Restart Now in the Hub's language picker now lists the apps that were busy and keep the old
  language until they next open.

## [1.42.3] - 2026-09-28

### Added

- Language picker (🇬🇧 English / 🇻🇳 Tiếng Việt / 🖥 System) in General. Set in the Hub, it
  applies to every TMT app; each module app can also pick its own. A restart applies it.

## [1.42.2] - 2026-09-28

### Changed

- Each app now has its own version number: the Hub and every module app (TMT Pulse, TMT Clip,
  …) are versioned and released separately.

## [1.42.1] - 2026-09-28

### Fixed

- TMT Pulse: the Location row shows the country flag instead of garbled characters.

## [1.42.0] - 2026-09-28

### Fixed

- Hub Apps: a lone Start/Open button now lines up at the card's right edge like Open/Quit.
- TMT Wave keeps showing system audio after the Mac or its display wakes from sleep: capture
  restarts on wake, and restarts by itself when it stops delivering (up to three tries, then the
  usual failure message) or delivers only silence while another app plays.

## [1.41.0] - 2026-09-28

### Fixed

- Features that link two apps work again now that each module is its own app. In TMT Wave's
  fullscreen view, R records the screen through TMT Rec, and opens Rec in the background if
  it is not running. TMT Snap's window pick can select Wave's fullscreen view again. With TMT
  Rec not installed, R does nothing.
- The Beta Hub names the apps it lists with their Beta names ("TMT Snap Beta").

## [1.40.0] - 2026-09-28

### Added

- TMT Utilities is open source under the Apache License 2.0. The repository now has a LICENSE,
  NOTICE, a README that introduces every app, contributing guidelines, a security policy and
  a code of conduct. Source files carry SPDX licence headers.

### Changed

- The copyright line in the About panel now reads `© 2026 Thu Tran (TMT Electronic)`.

## [1.39.0] - 2026-09-28

### Changed

- The source tree is ready to be published: internal references and local paths are gone
  from comments and test fixtures, and a new `check_public_hygiene` test keeps them out.

## [1.38.0] - 2026-09-28

### Fixed

- Term: SSH prompts are hardened. Server text can no longer mimic the host-key question, saved
  passwords and passphrases stay in memory that is wiped after use, the terminal no longer stalls
  while drawing during heavy output, and SSH refuses to start without its own data folder instead
  of borrowing another channel's known_hosts.

## [1.37.0] - 2026-09-28

### Added

- Term: SSH hosts with an encrypted vault, xterm-256color terminal and tabs. A sidebar lists SSH
  hosts (by group; add, edit, duplicate, delete) and serial ports; double-click opens a tab.
  Settings: unlock the SSH vault with Touch ID, use Option as Meta key.
  Serial ports now open as tabs next to SSH sessions. SSH runs the system `/usr/bin/ssh` with the
  app's own known_hosts file (a jump host is checked against it too). Saved passwords and key
  passphrases answer only ssh's own prompts for that host, never a jump host's or server-worded
  prompt, and only those prompts offer to save.

## [1.36.0] - 2026-09-27

### Changed

- Permissions are asked at the moment a feature needs them, with an explanation first:
  Snap explains Accessibility before its first live selection (no system prompt; the selection
  is frozen until it is granted; opening System Settings from it cancels that capture); Cam's
  "notify" option now starts off and asks for Notifications when turned on, unticking it with a
  note and a settings button when refused (an option left on without permission shows off);
  Wave's settings button opens Screen & System Audio Recording directly and the visualizer says
  "Double-click to close" when Esc cannot reach it; Sweep asks once before looking in
  ~/Library/Containers. Every "Open System Settings" button now opens the exact Privacy pane.

## [1.35.2] - 2026-09-27

### Changed

- Hub: a stopped background app shows Start; a running app shows Open (brings up its window) and
  Quit, one above the other. Tools used on demand (Sweep, Term) show Open and are left out of
  Start All. Open All is now Start All and hides once every background app is running.
- Hub: smaller window with a narrower sidebar; the app list scrolls under a fixed header. Each
  card shows its version at the bottom right, and a long description wraps instead of being cut.
- TMT Sweep opens its window at launch, like TMT Term.

## [1.35.1] - 2026-09-27

### Fixed

- Pulse: the metric panel is slightly wider so a full IPv6 address fits on one line.
- TMT Rec no longer registers Snap's ⌘⇧S hotkey or shows a Snap section in its Settings; it
  keeps only Snap's area/window picker.

## [1.35.0] - 2026-09-27

### Added

- TMT Term: serial terminal with hot-plug, ASCII/HEX view, macros, logging and a plotter.

### Changed

- Module apps drop the sidebar: the module fills the window, General and About sit behind a gear
  in the title bar, and the window can go full screen. The circuit background scales with the
  window.

## [1.34.0] - 2026-09-26

### Added

- Pulse: the Network panel shows the public IP and its location (country flag, city, ISP) from
  the TMT server; Settings → Pulse → Network can turn it off, and then no request is made.

### Changed

- Pulse: Data Usage remembers the selected range (Today / 24h / 7d / 30d) across restarts.
- Pulse: the IPv6 row is labelled "IPv6" and long addresses wrap instead of cutting off the label.
- Project rule: outbound calls are allowed only to the TMT server, for features with an off switch.

## [1.33.7] - 2026-09-26

### Changed

- Hub: an installed app's card button reads Quit while the app runs and quits it normally;
  it reads Open while the app is closed.
- Hub: the Apps page looks for installed apps again whenever its window comes to the front, so
  an app installed while the Hub is open shows up without a restart.
- Hub: an Open All button in the Apps header opens every installed app that is closed.
- Settings window (every app): the left menu is a fixed 190 pt wide instead of stretching to
  240 pt; the page gets the extra room. Hub cards show the version as `v1.2.3`.

## [1.33.6] - 2026-09-26

### Changed
- Clip, Snap and Rec: settings pages in the Circuit Navy look.

## [1.33.5] - 2026-09-26

### Changed
- Mic, Cam and Wave: settings pages in the Circuit Navy look.

## [1.33.4] - 2026-09-26

### Fixed
- Hub: lists, counts and opens only the apps of its own channel — the prod Hub no longer falls
  back to Beta apps (and the Beta Hub no longer to prod ones).

## [1.33.3] - 2026-09-26

### Fixed
- Snap: a picked window is cropped to its visible shape — no transparent margin, no
  popover arrow, and no square backdrop behind rounded corners, which stay transparent.
- Snap: clicking a popover (e.g. a menu bar app's panel) captures the window instead of a
  rectangle of the screen around its body.

## [1.33.2] - 2026-09-26

### Changed
- Pulse: settings page in the Circuit Navy look — header, cards and status LEDs.

## [1.33.1] - 2026-09-26

### Changed
- Sweep: Circuit Navy look — apps and leftovers cards that fill the window, themed buttons and
  selection.

## [1.33.0] - 2026-09-26

### Changed
- New "Circuit Navy" look for every TMT app window: a faint circuit-board background with signal
  pulses, a Dock icon with its own menu while the window is open, and a window that reopens where
  it was left (no full screen).
- The Hub lists the apps as cards (status light, version, Open, menu bar icon switch) under a
  header showing how many apps are running.

## [1.32.0] - 2026-09-26

### Added
- Module apps copy their own settings and data (e.g. Clip history, Pulse network usage) from the
  old all-in-one on first launch, once, without touching the original; the Hub notes once that
  macOS permissions must be granted again for each app.

## [1.31.0] - 2026-09-26

### Added
- The Hub can show or hide each app's menu bar icon (Pulse: its metrics), also while the app is
  closed, and its robot shows Mic and Cam state again.

### Changed
- Module apps use bundle ids under the Hub's family: `com.tmt.utilities.<module>` (was
  `com.tmt.<module>`); a TMT Pulse installed from an earlier DMG is a different app.
- Each app declares only the permissions it uses: Wave system audio, Rec microphone (and its
  audio-input entitlement); the Hub and the other apps declare none.

## [1.30.0] - 2026-09-26

### Changed
- Module apps no longer show the Hub's robot icon. Clip, Snap, Rec, Mic, Cam, Wave and Sweep have
  their own small menu bar icon (Mic and Cam show their state in its color; ⌘-drag to hide).
  Every module app has its own icon and DMG.

## [1.29.0] - 2026-09-26

### Changed
- TMT Utilities is now a Hub: it no longer contains the modules; it lists the TMT apps installed
  on this Mac (running state, version, Open). Install each module app (TMT Pulse, …) separately.

## [1.28.0] - 2026-09-26

### Added
- TMT Pulse: standalone Pulse app with its own icon and DMG (`tmt-pulse-…dmg`); logos for every
  module in `assets/brand/images/`.

## [1.27.1] - 2026-09-26

### Added
- Release packages are named per product (`tmt-pulse-v…-macos-arm64.dmg`); the DMG window lays
  out every product's app. Single-module DMGs are built on demand from a tagged release.

## [1.27.0] - 2026-09-26

### Added
- Build-time product profiles (`-DTMT_PRODUCT=all|pulse|clip|snap|sweep|mic|cam|wave|rec`):
  one module per app with its own name and bundle id (`TMT Pulse`, `com.tmt.pulse`); `all`
  stays `TMT Utilities`. `rec` also carries Snap, which it builds on.

## [1.26.0] - 2026-09-26

### Changed
- Pulse: the CPU, Memory and Network panels open with their top-app lists already filled
  (per-app sampling now runs in the background). The Network list keeps apps that went quiet
  at 0 until a busier app replaces them, so it always shows up to 5 rows.

## [1.25.0] - 2026-09-26

### Fixed

- Snap: with the Wave fullscreen view open, clicking the screen in window pick captures the Wave view instead of the window behind it.

## [1.24.1] - 2026-09-26

### Fixed

- Wave: recordings made with Rec while playing through Bluetooth (AirPods) keep the visualizer in sync with the recorded audio (the visuals no longer trail it by the headphones' latency).

## [1.24.0] - 2026-09-25

### Changed

- Wave fullscreen: DJ-style corner readouts — an LED level meter with peak hold and a CLIP lamp (plus small PEAK/RMS dBFS numbers), a large BPM with beat dots in the effect's colour (dimmed until the tempo is steady), output device and sample rate, and a session timecode (replaces the app name and wall clock). While recording, that corner is hidden so no counter is burnt into the video; the recording time runs in the REC badge instead, which captures leave out. H hides or shows the readouts (remembered).
- Wave fullscreen: clearer motion — auto gain, Hann and spectral-tilt compensation, a peak-emphasis curve and a faster fall, so beats read as distinct bumps at any volume.
- Wave fullscreen sparkles: each beat burst has its own colour (kept while it flies), and bursts spread across the whole spectrum instead of piling up on the bass side (left).
- Wave fullscreen: with no sound it always shows the same calm breathing grid (also right after opening, instead of a blank or frozen screen), and the camera starts at a random position each time.

## [1.23.1] - 2026-09-25

### Changed

- Wave: stops capturing system audio while neither the mini meter nor fullscreen is shown (settings show "Paused"); showing the meter or the fullscreen shortcut resumes it.

## [1.23.0] - 2026-09-25

### Added

- Pulse: the Network panel shows how much data was downloaded and uploaded Today, in the last 24 hours, 7 days or 30 days, with hourly or daily bars (hover a bar to see its time and amounts). Usage is kept for about 400 days in `~/Library/Application Support/<bundle id>/Pulse/usage.bin` and is only counted while TMT Utilities is running.

## [1.22.0] - 2026-09-25

### Added

- Pulse: the Network panel lists the top 5 apps using the network right now, with download and upload speed per app (helper processes count toward their app). The list only runs while the panel is open and is hidden when macOS does not provide per-app network data.

## [1.21.0] - 2026-09-25

### Added

- Rec: record the full screen, one window or an area to HEVC .mov or H.264 .mp4 with system audio (on by default) and the microphone (off by default). ⌘⇧5 opens the panel (turn off the macOS shortcut first), a 3-second countdown precedes recording, its own two-line menu bar item (shown while Rec is open or recording, ⌘-drag to place) shows the elapsed time with a blinking red dot, and ⌘⇧E stops and saves to the Desktop (folder configurable).
- Wave fullscreen: press R to record the visualizer screen through Rec (system audio on, microphone off, no countdown); a "● REC" badge that stays out of the video shows while recording, R again or closing Wave stops and saves.
- Wave fullscreen: the mouse pointer and the mini meter overlay are hidden while it is open; both come back when it closes.
- Wave: ⌘⇧8 (or a Wave setting) shows or hides the floating mini meter; the choice is remembered. Recording the Wave fullscreen on a notch screen leaves out the strip beside the notch, so the macOS privacy dots are not in the video.

## [1.20.0] - 2026-09-25

### Added

- Wave: global shortcut to open the fullscreen visualizer (⌘⇧0 by default, changeable or off in
  the Wave settings).
- Wave fullscreen: colours now move with the music — the hue drifts faster when it's loud and
  strong beats crossfade to another colour style (new rainbow-style effect added).
- Wave fullscreen: "magic" sparkles — loud bands throw glowing particles that rise, spread and
  fade, with a bigger burst on strong beats, coloured in soft gradients of the current palette.
  On by default; toggle in the Wave settings.

### Changed

- Wave fullscreen: top-right shows the estimated tempo (BPM) instead of the band index, in a
  fixed-width field so it no longer jumps; bottom-right shows the system clock.
- Wave fullscreen: close by holding Esc (~1 s, with a progress ring) instead of pressing it
  twice. The app takes focus while the visualizer is up so Esc no longer reaches the app behind,
  and focus goes back to that app on close; it stays up across desktop switches and takes focus back on return. Keeping
  Esc held after it closes makes no system beep: the key is swallowed until released.

## [1.19.0] - 2026-09-25

### Added

- Snap: Output Size setting — Native (screen pixels, default), 1× (point size: Retina captures
  downscaled) or 2× (1× displays upscaled). High-quality Lanczos scaling; the saved PNG and the
  clipboard image carry the matching DPI; no scaling when the size already matches.

## [1.18.0] - 2026-09-25

### Added

- Snap: while selecting an area, the part of the screen under the pointer is detected and
  highlighted with its size — the smallest meaningful region of the app (an editor, a side
  panel, a sidebar…) or, over the title bar / toolbar, the whole window. Click (without
  dragging) to capture it: a region as that exact area, a whole window on its own (covered parts
  included, transparent corners, no shadow), the bare desktop as the whole display. Dragging
  still selects an area. Region detection uses Accessibility (window level without it); works
  for app windows, the menu bar, the Dock and open menus. In Static mode a window image is taken
  at the moment of the click.

## [1.17.0] - 2026-09-25

### Added

- Snap: area selection shows a round magnifier next to the pointer as soon as the shortcut is
  pressed: the pixels around the pointer ~3× (with a pixel grid when pixels are large enough), a crosshair on the centre pixel
  and its pixel coordinates, so a corner can be lined up exactly. It flips at screen edges
  together with the size readout. Works in both capture modes: Static zooms the frozen frame,
  Dynamic streams only a tiny region around the pointer while you select.

## [1.16.0] - 2026-09-25

### Added

- Wave: double-clicking the floating meter opens a fullscreen 3D spectrum terrain visualizer
  (48 log-frequency bands scrolling into the distance, slow auto-orbiting camera, HUD readouts
  in all four corners). Esc or another double-click closes it instantly; it never steals focus
  and only opens while Wave is on and capturing audio. Stays on the Space it was opened on —
  swiping to another desktop leaves it undisturbed.

## [1.15.0] - 2026-09-24
### Added

- Wave: a small floating meter with three bars — bass, mid and treble — for the sound your Mac is
  playing (macOS 14.2+). Drag it anywhere; it stays above other windows and on every Space. Off by 
  default — switch it on in the new Wave section of the main window. macOS asks once for permission
  to record system audio; audio never leaves your Mac. The bars only move while something plays.
  Windows support comes later.

## [1.14.0] - 2026-09-24

### Added

- Cam: the menu bar robot's antenna turns red and pulses while any camera is in use, with an optional
  notification when a camera turns on (macOS has no way to switch cameras off). The Windows
  platform layer can block every camera through the per-user privacy switch (tray UI later).

## [1.13.1] - 2026-09-24

### Changed

- Clip: copying or pasting several text cards together saves the combined text as a new item at
  the front, joined in the order they were selected (e.g. right to left puts the rightmost first).

## [1.13.0] - 2026-09-24

### Added

- Mic: mute every microphone at once with a global shortcut (⌘⇧M by default, changeable in the new
  Mic section of the main window). Microphones plugged in while muted stay muted, and while muted Mic
  keeps them muted even if another app or System Settings turns them back on — unmute with the
  shortcut. The mic is turned back on when the app quits (can be switched off).
- A little AI robot in the menu bar shows the app's status: its mouth lights up cyan while the mic
  is on and red while muted. Click it for a small About popup (logo, name, version) where the robot
  flies around at random and dodges your pointer, with a button that opens the main window. Only real microphones are muted: virtual
  devices (Teams, Zoom, BlackHole…) carry what the real mic picks up.

### Changed

- Pulse panels no longer show the app and Sweep icons at the bottom: open the app from the new
  TMT Utilities menu bar icon, and Sweep from its section in the main window.

## [1.12.1] - 2026-09-24

### Fixed

- Clip: pasting several images at once into Chromium/Electron apps (Claude, Slack…) now delivers
  every image, not just the first one.

## [1.12.0] - 2026-09-23

### Added

- Sweep: uninstall other apps cleanly. Open it from the new trash icon next to the app icon at the
  bottom of any Pulse panel, or from the Sweep section of the main window. Pick or drop an app to see
  the app and what it left in your Library (caches, settings, containers…), then move the checked
  items to the Trash. Apple apps and TMT Utilities itself are protected.

## [1.11.0] - 2026-09-23

### Security

- Release builds are hardened: the app is signed with the hardened runtime, symbols are hidden
  and stripped (debug info lives only in a private dSYM zipped to `release/symbols/`, never in the
  DMG), and the binary no longer contains absolute source paths.
- The DMG window layout no longer embeds a local user path.
- Signing is ready for a Developer ID identity: set `TMT_CODESIGN_IDENTITY` and
  `TMT_NOTARY_PROFILE` to timestamp, sign, notarize and staple the release DMG.

## [1.10.0] - 2026-09-23

### Changed

- Pulse: each metric (Memory, CPU, Temperature, Network) is its own menu bar item. Clicking one
  opens a panel with a 60-second chart and details (top processes for CPU and Memory; peak
  download/upload, interface, local IP and Wi-Fi name when available for Network).
- All settings and Clip/Snap actions moved from the menu into the new TMT Utilities window,
  opened from the app icon at the bottom of any panel.

## [1.9.1] - 2026-09-23

### Fixed

- Clip: after Delete in the picker the selection stays where the deleted cards were instead of
  jumping back to the first card.

## [1.9.0] - 2026-09-23

### Added

- Clip: select several cards in the picker with Shift+←/→ or Shift+click. Cmd+C copies them all at
  once (text joined one per line; images and files as separate items) and Return pastes them.
  Delete removes the selected cards from the history (Cmd+Delete while typing in the search field).

## [1.8.1] - 2026-09-23

### Changed

- Clip: copying something that is already in the history moves its card to the front instead of
  adding a duplicate card; duplicates left by earlier versions are merged on launch.

## [1.8.0] - 2026-09-23

### Added

- Clip: search in the picker. The search bar stays hidden until you type, then slides in with an
  animated gradient glow. Matching ignores case and Vietnamese diacritics and covers text/link
  content, file names, the source app and type keywords (`lin` → links, `im`/`hinh` → images).
  Filter chips (All/Text/Link/Image/File, in the kind colours) narrow by kind; Cmd+←/→ switch
  filters. Esc clears the search first, then closes.

### Changed

- Clip: smaller cards with more padding around the card strip, a lighter panel, and a faint
  animated gradient glow along the picker edge.

## [1.7.2] - 2026-09-23

### Changed

- Clip: the card header no longer repeats the kind ("TEXT Text"): line 1 is the source app name,
  line 2 the kind badge and the age; the footer no longer repeats the app name and keeps only the
  path.

### Fixed

- Clip: the text preview on a card can no longer be selected; clicking anywhere on the card pastes
  the whole clip.
- Clip: long lines in a card preview now wrap at word boundaries instead of being cut off at the
  card edge; "…" marks only the end of the last visible line.

## [1.7.1] - 2026-09-23

### Fixed

- Snap: the shortcuts now work while the TMT Utilities status menu is open (before, nothing
  happened until the menu was closed). Full-screen capture keeps the menu open so it is in the
  shot; area capture keeps it open too when Accessibility is granted, otherwise it closes the menu
  first. A press is never captured twice.

## [1.7.0] - 2026-09-23

### Added

- Clip: card headers take the source app's colour (from its icon), with a small badge that keeps
  the content kind's colour. Grey icons, unknown sources and Universal Clipboard items keep the
  kind colour; light app colours are darkened so the white header text stays readable.

## [1.6.2] - 2026-09-23

### Fixed

- Clip: images copied by Snap now show TMT Utilities as their source app instead of whichever app
  was active last (or none). Clip honours the `org.nspasteboard.source` marker, so other apps that
  copy without activating and set it are credited correctly too.
- Clip: image previews sit inside a small margin with rounded corners instead of running edge to
  edge across the card.

## [1.6.1] - 2026-09-23

### Fixed
- Snap area capture keeps another app's open menu or popover (Wi-Fi, Control Center, app menus).
  With Accessibility allowed, Dynamic mode reads the selection drag through an event tap, so no
  click reaches the system: the menu stays open over the live screen and is in the shot. Without
  Accessibility, an open menu makes that capture freeze the screen first.
- Pressing a shortcut several times while the TMT Utilities menu was open no longer runs it several
  times when the menu closes.

## [1.6.0] - 2026-09-23

### Changed
- Snap area capture no longer freezes the screen by default: in the new **Dynamic** mode the
  screen keeps running while you select and the image is taken the moment you release the mouse;
  the app you are capturing stays active. **Static** mode (Snap › Capture Mode) keeps the old
  freeze-first behaviour for tooltips and menus that vanish on focus change.
- Snap keeps everything that is on screen: TMT Utilities' own menu bar item and an open Clip picker
  are captured too (only the selection overlay is left out), and pressing the Snap shortcut no
  longer closes the Clip picker.

## [1.5.1] - 2026-09-23

### Fixed
- Updating the app no longer loses the Screen Recording / Accessibility permission: builds are
  signed with a fixed local identity (`tools/signing/setup-local-identity.sh`, once per Mac)
  instead of ad-hoc, so macOS recognises every new build as the same app. Grant the permissions
  one last time after the first signed build.

## [1.5.0] - 2026-09-23

### Fixed
- The Beta app shows its own name ("TMT Utilities Beta") in the menu (About, Quit), the menu bar
  accessibility label and the permission alerts, so Beta tells you to enable the right entry in
  System Settings. Same on Windows (About, Exit, startup error).

## [1.4.3] - 2026-09-23

### Fixed
- Snap (and Clip) shortcuts now work while the TMT Utilities menu is open: the menu closes and
  the capture starts.

## [1.4.2] - 2026-09-23

### Changed
- Every ship into `beta` now releases prod automatically: `main` is synced to `beta`, prod is
  built from `main`, installed and tagged `vX.Y.Z`, and the Beta app is removed.

## [1.4.1] - 2026-09-23

### Changed
- Prod (`TMT Utilities.app`) is built only from a clean `main`; `beta` now builds the Beta app.
  Releasing prod is a separate step: sync `beta` into `main`, build prod there, tag `vX.Y.Z`.

## [1.4.0] - 2026-09-23

### Added
- `cmake --build build --target release` packages the app into `release/`: a drag-to-install
  DMG on macOS (`tmt-utilities-vX.Y.Z[-beta]-macos-<arch>.dmg`), a zip of the `.exe` on Windows
  (`tmt-utilities-vX.Y.Z[-beta]-windows-x64.zip`). README has a "Share a build" section.
- The DMG opens as a styled install window: branded background, the app on the left, an arrow
  to `Applications` on the right, and a short install / first-launch guide.
- Copyright `© 2026 TMT Electronic` in the macOS About panel, the Windows file properties and
  About box, and the DMG window.

## [1.3.1] - 2026-09-23

### Changed
- Pulse menu bar text uses Medium labels and Bold values so the metrics read closer to
  neighbouring status icons.
- The work-in-progress build channel is renamed from **dev** to **beta**: `TMT Utilities Beta.app`,
  version `vX.Y.Z-beta`, bundle id `com.tmt.utilities.beta`, Windows settings under `Pulse Beta`,
  `-DTMT_RELEASE_CHANNEL=prod|beta`. The beta app starts with fresh settings, Clip history and
  macOS permissions; the old `TMT Utilities Dev.app` can be deleted.

## [1.3.0] - 2026-09-22

### Added
- Snap module (macOS 14+): ⌘⇧S selects an area on a frozen frame of every display (Shift = square,
  Esc cancels), ⌘⇧F captures the display under the mouse. Screenshots are saved as PNG to the Desktop
  and copied to the clipboard. Shortcut pairs ⌘⇧S/⌘⇧F, ⌘⇧4/⌘⇧3 or ⌥⌘S/⌥⌘F, enable/disable in the
  Snap menu. Needs Screen Recording permission; on macOS 13 the menu shows "Requires macOS 14".
  English and Vietnamese UI.

## [1.2.0] - 2026-09-22

### Added
- Clip module (macOS): clipboard history for text and images kept for 30 days; ⌘⇧V opens a card
  picker at the bottom of the screen and pastes the chosen item (Accessibility permission; without
  it the item is copied only). Shortcut choice (⌘⇧V / ⌥⌘V / ⌃⌘V), pause capture, clear history,
  enable/disable. Password-manager items are never captured. English and Vietnamese UI.

### Changed
- Two build channels only: **prod** (`TMT Utilities.app`, shipped code) and **dev**
  (`TMT Utilities Dev.app`, uncommitted/in-progress code) with separate settings, data and
  permissions; the beta channel is gone.
- The version shown to users (About, Windows version info) is prefixed with `v` (`v1.1.0`, `v1.1.0-dev`).
- Clip picker: full-width panel flush with the screen's bottom edge, with a system-adaptive
  blurred background (light/dark follows macOS instead of a fixed grey). Four card kinds with
  coloured badges — Text (blue), Link (purple), Image (green), File (orange). A single http(s)
  URL copied as text now shows as a Link card; files/images copied in Finder are classified
  correctly (a single copied image file shows as an Image card, other Finder copies show as a
  File card with the first file's icon and name) and paste back as the original files.
- Clip cards: Paste-style polish — richer footers (character/line counts, image dimensions and
  byte size, file size, link host), edge-to-edge image previews with a checkerboard behind
  transparent PNGs, a monospaced body for text that looks like code, hover/selection borders,
  and ages that keep refreshing while the picker is open.

### Fixed
- Clip: the source app recorded on a captured item is now the last app that was actually
  frontmost (activated), not whatever happened to be frontmost when the watcher's 0.5 s tick
  ran — a notification banner briefly frontmost right after a copy no longer becomes the shown
  source.
- Clip: copying an image file in Finder now keeps its original file path, and pasting writes both
  the file and the image data so Finder/Mail paste the file while image editors still get pixels.
- Clip cards: smaller (240 × 260), with a two-line footer shared by every kind — a meta line
  (unchanged: characters/lines, host, image size, file size) and an origin line ("App name" or
  "App name · path", tooltip = full path), replacing the old image caption strip and file folder
  line. Images keep their original aspect ratio (letterboxed, no cropping) instead of being
  cropped to fill the card. The header's app icon now sits on a white contrast plate so a
  same-hued icon (e.g. Finder's blue face on a Text card's blue header) no longer blends into the
  background.

## [1.1.0] - 2026-09-22

### Added
- `cmake --install build` installs the app into `/Applications` (re-signed), so Spotlight and Launch at Login use the installed copy.
- Windows 10/11 x64 build: Pulse tray icon with CPU / Memory / Upload / Download tooltip,
  popup menu (Refresh Rate, Show Metrics, Launch at Startup, About, Exit), English and
  Vietnamese UI. Temperature is shown as unavailable on Windows.

### Changed
- App bundle is named `TMT Utilities.app` / `TMT Utilities Beta.app`.
- Network rates drop a pointless `.0` (`5 KB/s`, `1 MB/s`); one decimal kept when meaningful (`1.2 KB/s`).

## [1.0.0] - 2026-09-22

### Added
- Pulse module: shared C core (data model, `MonitorBackend`, sampling, formatting).
- Pulse module: macOS menu bar monitor — memory, CPU, CPU temperature (Apple Silicon), upload/download speed.
- Menu with live values, refresh rate (1/2/5 s), per-metric visibility, Launch at Login, About.
- Memory pressure (wired + compressed) in the menu; Show › Memory can display used memory (default) or pressure.
- App icon from the TMT Utilities brand logo.
- English and Vietnamese UI.
- Prod/beta build channels (`1.0.0` / `1.0.0-beta`).
