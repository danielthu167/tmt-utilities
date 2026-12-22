# Changelog — TMT Pulse

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.51.0] - 2026-12-22

### Added
- Windows: a Data usage submenu with the download and upload totals for today, the last 24 hours, 7 days and 30 days, counted while Pulse runs and kept in `%LOCALAPPDATA%\<bundle id>\Pulse\usage.bin` (one file per channel, the same format as on macOS).
- Windows: Public IP and Location rows in the network section, from one HTTPS request to the TMT server (`/api/v1/whoami`: no cookies, no body, no identifiers) made when the menu opens, reused for 5 minutes and dropped when the network changes. "Show public IP (queries TMT server)" turns it off (on by default, as on macOS); while it is off no request is made.
- Windows: the CPU row shows the user and system share, the memory row the used and total amount, and a new row the highest download and upload rate of the last 60 seconds.
- `pulse-probe public-ip [beta]` (Windows) runs the public IP lookup once.

### Changed
- Windows: the top processes and top network apps are sampled on the sampling worker instead of the UI thread (`pulse_sampler_set_procs` / `pulse_sampler_set_netapps` now work on Windows); a new sort order shows at once, and waking from sleep resets their baselines on the worker.

### Removed
- macOS: the TMT cooling stand link (Temperature panel row, settings card, Bluetooth permission). Pulse no longer uses Bluetooth.

### Fixed
- Windows: the public IP result reaches the menu through a queue inside the app; the window message no longer carries a pointer, so a stray or forged one cannot crash Pulse.

## [1.50.0] - 2026-12-17

### Added
- macOS: Pulse sends the CPU temperature to the TMT cooling stand over Bluetooth every 2 s, so the stand sets its fan speed. It connects to the first stand it finds, remembers it and later reconnects only to that one (after the stand restarts, after Bluetooth goes off and on, after the Mac wakes). Before the Mac sleeps it tells the stand once, so the fans stop. With no temperature reading nothing is sent and the stand runs on its own.
- macOS: the Temperature panel shows the stand's fan speed and mode ("Cooling stand: 45% (Auto)" or "not connected"); Settings › Pulse has a "TMT cooling stand" card to turn sending on or off (on by default) and to forget the stand. The first start asks for Bluetooth permission.

## [1.49.8] - 2026-11-17

## [1.49.7] - 2026-11-16

### Added
- Windows: Show > Temperature turns the temperature on or off in the tray tooltip (shown after memory while a reading is available); the choice is remembered.
- Windows: Top processes can be sorted by CPU or by memory; the choice is remembered.
- Windows: the network section shows the Wi-Fi network name while the connection is Wi-Fi (no row when the WLAN service is off or location access is denied).

## [1.49.6] - 2026-11-11

## [1.49.5] - 2026-11-04

### Fixed
- macOS: network rates, the 60 s graph and data usage count only the primary (default-route) interface, cached and refreshed every few seconds; device-to-device links (`anri*`), VM interfaces (`vmenet*`, `feth*`) and link-local-only adapters no longer inflate the totals. With no primary interface the filtered set is counted, now also excluding `anri`, `vmenet` and `feth`.
- Windows: include the IP address type definitions before using interface counters.
- Windows: include the PDH status declarations for the temperature counter.
- Windows: bound the process-name cache used by the tray controller.

## [1.49.4] - 2026-10-17

## [1.49.3] - 2026-10-17

## [1.49.2] - 2026-10-17

## [1.49.1] - 2026-10-17

### Added
- Windows: the shared host now answers the Hub over a `TMTHubLink` window (announces itself at start and on request, reports its tray icon as shown, defers language changes to the OS language). Not yet built or run on Windows.

## [1.49.0] - 2026-10-17

### Added

- Windows: CPU temperature from the PDH Thermal Zone counter, network info (connection kind, IPv4, IPv6) for the default-route interface, a Top processes list and a Top network apps list (ETW, hidden when the session cannot start without elevation). Both lists are opt-in (Show menu, off by default). Not yet built or run on Windows.

### Changed

- Windows: shared string IDs moved to 150-199 so Pulse owns 100-149.

## [1.48.1] - 2026-10-17

## [1.48.0] - 2026-10-15

## [1.47.0] - 2026-10-15

## [1.46.0] - 2026-10-14

### Changed

- Windows: Pulse's tray logic (tooltip, refresh rate, Show Metrics) moved into a module controller behind the shared tray host. Settings stay under `Software\TMT\Pulse` (`Pulse Beta` on beta) and string IDs keep their numbers. Not yet built or run on Windows.

## [1.45.9] - 2026-10-14

## [1.45.8] - 2026-10-14

## [1.45.7] - 2026-10-09

## [1.45.6] - 2026-10-01

## [1.45.5] - 2026-10-01

## [1.45.4] - 2026-10-01

## [1.45.3] - 2026-10-01

## [1.45.2] - 2026-09-30

## [1.45.1] - 2026-09-30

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
