# Contributing to TMT Utilities

Thank you for your interest! **Everyone is welcome to contribute:** bug fixes, new features,
new modules, translations, docs or plain bug reports. You don't need to ask before starting
on something small. For bigger changes, open an issue first so we can agree on the approach.

The project is young and still changing quickly. Don't worry about getting everything perfect,
because review is a conversation.

## How it works

1. **Fork** the repository and create a branch from `main` (`fix/clip-paste`,
   `feature/pulse-gpu`, …).
2. Make your change, and build and test it locally (see below).
3. **Open a pull request** against `main`. Describe what changed and why, and add screenshots
   for UI changes.
4. The maintainer (**@danielthu167**) **reviews every pull request**, may ask for changes,
   and **merges** it when it's ready. Contributors are credited in the changelog.

Bug reports and feature ideas go in GitHub Issues. Please include your macOS or Windows version,
your Mac model (Apple Silicon or Intel), the app and version (About panel), and steps to reproduce.

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release          # the Hub
cmake --build build
ctest --test-dir build --output-on-failure

cmake -S . -B build-pulse -DCMAKE_BUILD_TYPE=Release -DTMT_PRODUCT=pulse   # or one app
cmake --build build-pulse
```

On Windows, see the Windows section of the README (MSVC, Ninja, and Pillow for the icons).

All tests must pass. `ctest` also runs a few repository checks. Two to know about:
`check_localizations` checks that English and Vietnamese strings match, and
`check_public_hygiene` checks licence headers and personal or internal data.

## Project layout

```
modules/<name>/core/        portable C99 logic, no OS headers
modules/<name>/platform/    OS-specific C (macos/, windows/)
app/macos/                  AppKit host (Objective-C), one controller per module
app/windows/                Win32 host (C++)
resources/                  localized strings (en, vi)
tests/                      C unit tests + CMake checks
```

## Guidelines

**Architecture**
- Native only: C99 core, Objective-C + AppKit on macOS, C/C++ + Win32 on Windows.
  No Electron, Qt, SwiftUI, React Native or .NET, and **no third-party dependencies**.
- Modules never depend on each other. A module's `core/` never includes AppKit, Foundation or
  Win32 headers, and only the app layer knows about more than one module.
- Keep Windows possible: anything the UI needs goes through a platform-neutral C interface
  first.
- Don't spawn shell commands or parse CLI output (`top`, `ps`, `netstat`…). Use the OS APIs.
- Private APIs only when resolved at runtime (`dlsym`) and failing safe.
- Hot paths (e.g. Pulse sampling): no allocation per tick, reuse buffers, update the UI only
  when the text changes, and use a monotonic clock for rates.
- No telemetry or analytics.

**Style**
- Folders and CMake targets: `kebab-case`. C files: `snake_case.c/.h` with module-prefixed
  symbols (`pulse_*`). Objective-C: `PascalCase.h/.m`. Types: `PascalCase`.
- Build with `-Wall -Wextra` and no new warnings. Don't silence warnings without a good reason.
- Code, identifiers, comments and commit messages are in English.

**User-facing text**
- Never hardcode UI strings. On macOS, use `NSLocalizedString` and add the key to **both**
  `resources/macos/en.lproj/Localizable.strings` and `vi.lproj/Localizable.strings` in the same
  change. On Windows, use the string table in `resources/windows/app.rc` (`en-US` + `vi-VN`).
  If you don't speak Vietnamese, add your best English text in both files and say so in the PR,
  and the maintainer will translate it.

**Every change**
- Add a line under `## [Unreleased]` in the changelog of each app you change
  (`modules/<name>/CHANGELOG.md`; shared code and the Hub: `CHANGELOG.md`).
- New source files start with the licence header:
  ```c
  // SPDX-License-Identifier: Apache-2.0
  // Copyright 2026 Thu Tran (TMT Electronic)
  ```
  (use `#` in CMake, Python and shell files). You may add your own copyright line under it.
- New images or other assets must be your own work, or come with a compatible licence noted in
  the PR.
- This is a public repository. Keep secrets, personal data and local paths out of code,
  fixtures and commit messages.

## Licence

By submitting a pull request, you agree that your contribution is licensed under the
[Apache License 2.0](LICENSE), like the rest of the project (section 5 of the license).

## Code of conduct

Be kind and constructive. See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
