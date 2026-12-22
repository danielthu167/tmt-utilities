# Changelog — TMT Clip

SemVer. Heading `## [X.Y.Z] - YYYY-MM-DD` is stamped when a release is cut.
Releases up to 1.42.1 were shared by every app; see the root CHANGELOG.md.

## [Unreleased]

## [1.54.0] - 2026-12-22

### Added
- Windows: copied images are recorded (from the PNG, DIB or DIBV5 clipboard formats, stored as PNG) and pasted back as PNG plus a bitmap.
- Windows: the picker is a strip of cards along the bottom of the screen, like on macOS: a preview of the text, link, file names or image, the program it came from, its age and size, kind filters (Ctrl+Left / Ctrl+Right), search by text, note or program, a right-click menu, and a click on a card pastes it.
- Windows: notes on items (Ctrl+N or the right-click menu); search finds them.
- Windows: the shortcut can be chosen in the tray menu (Ctrl+Alt+V, Ctrl+Shift+V, Alt+Shift+V or Win+Alt+V).

### Changed
- Windows: a shortcut that another program already uses no longer opens a dialog at startup; the tray tooltip and menu say so and the picker still opens from the tray.

### Changed
- Windows: the history is kept in `%LOCALAPPDATA%` instead of the roaming profile; an existing history is moved once.

### Fixed
- An index that cannot be read for a moment (backup or antivirus software holding it) is no longer replaced by an empty history.
- After a damaged index, the item files it left behind are removed 30 days after the damage or on Clear History, and their ids are not reused.
- macOS: Clear History also removes the image copies made for pasting.
- Windows: the chosen item is pasted only when the target window really got the focus; otherwise it stays on the clipboard.
- Windows: a copied bitmap is copied out of the clipboard first and turned into a PNG after the clipboard is closed, so other programs are not kept waiting. Bitmaps over 40 megapixels (or a block larger than such a picture) are skipped before any memory is taken.
- Windows: a bitmap in the V5 format with colour masks placed after its header (as the clipboard makes them) is no longer read 3 pixels off.

## [1.53.6] - 2026-12-17

## [1.53.5] - 2026-11-17

## [1.53.4] - 2026-11-16

### Added
- Windows: in the picker, Ctrl+C copies the selected item without pasting, Delete removes it (Ctrl+Delete while typing a search) and Ctrl+P pins or unpins it; pinned items show a star and stay on top.
- Windows: Clear history asks for confirmation first.

### Fixed
- Windows: an item picked after opening the picker from the tray is pasted into the app used last, not into the taskbar.
- Windows: old items expire every hour and after the PC wakes from sleep, not only at startup.

## [1.53.3] - 2026-11-11

### Fixed
- macOS: images and text picked together and pasted into a terminal no longer glue the text onto the last image: the text gets a space next to each image.

## [1.53.2] - 2026-11-11

### Fixed
- macOS: the permissions window now notices a missing Full Disk Access (the old check passed while photo reads were denied), so Clip stays blocked until it is granted.
- macOS: several photos copied together on an iPhone or iPad each become an image card with a thumbnail, and paste into terminals and editors as images.

## [1.53.1] - 2026-11-11

### Fixed
- macOS: a copied image with no file (a TMT Snap capture, Copy image in a browser) gets its file only while Photos or Finder is frontmost, so Cmd+V into Chrome and web pages such as Google Translate pastes the image instead of a rejected file.
- macOS: one image picked into any app other than Photos or Finder is pasted as image data only, without its file.
- macOS: images and text picked together and pasted into a terminal keep their order: Clip waits for the terminal to attach the images before pasting the text.

## [1.53.0] - 2026-11-11

### Added
- macOS: a "Permissions needed" window at launch until Accessibility and Full Disk Access are both granted (Open Settings per permission, Quit); it shows again if one is lost while Clip runs.

### Fixed
- macOS: several cards pasted from the picker keep the order they were picked in, and images stay images in Chrome, Electron apps and terminals.
- macOS: a readable photo copied on an iPhone or iPad is recorded as an image (thumbnail, pixel size), not a file.

## [1.52.3] - 2026-11-07

### Fixed
- Windows: include the common-controls declaration for the clipboard search hint.
- macOS: the picker shows an item copied right before opening it, instead of missing it until the next open.

## [1.52.2] - 2026-10-17

## [1.52.1] - 2026-10-17

## [1.52.0] - 2026-10-17

### Added
- Windows: Clip app that records text and file lists, with a searchable history picker (Ctrl+Alt+V) and tray rows to open or clear the history and pause recording.

## [1.51.3] - 2026-10-17

## [1.51.2] - 2026-10-17

## [1.51.1] - 2026-10-17

## [1.51.0] - 2026-10-15

## [1.50.0] - 2026-10-15

## [1.49.0] - 2026-10-14

## [1.48.5] - 2026-10-14

## [1.48.4] - 2026-10-14

## [1.48.3] - 2026-10-09

## [1.48.2] - 2026-10-03

### Fixed

- Pasting a pick of images and text: it goes out as one rich-text item, so Notes and TextEdit
  get both. Pasted into a terminal it goes in twice, the images' paths first, then the text,
  so Claude Code takes the images as images.

## [1.48.1] - 2026-10-01

## [1.48.0] - 2026-10-01

### Added

- Password cards. A one-line secret copied from a password manager (Passwords, 1Password, … — anything that marks its copy as concealed) is now kept as a Password card instead of being skipped; Settings › Keep Copied Passwords turns this off. The card shows `••••••••`; its eye button, or holding ⌥ while the picker is open, shows the password. Passwords are stored encrypted (AES-GCM, key in the login keychain), with no plaintext or plaintext hash on disk, and are searchable by content, note, source app or "password"/"mật khẩu". Pasting a password marks it concealed, so clipboard managers do not record it; several cards pasted together with a password are not saved back as a new card.
- Change Type: right-click › Change Type, or click the kind badge on a card, to turn Text, Link and Password into each other. Only valid targets are offered: a Link must be a single http(s) URL, a Password a single line of at most 128 characters with no leading or trailing spaces. Images and files keep their type. The note and pin stay.

### Known limits

- A note on a Password card is stored like any note (not encrypted).
- Turning a Text card into a Password deletes its plain file, but a Time Machine backup or APFS snapshot taken earlier may still hold it.
- Clear History deletes the password keys from the keychain (unless a pinned password remains); removing the app with Sweep or resetting with the Hub does not.

## [1.47.1] - 2026-10-01

### Fixed

- Images now paste into Photos, which only imports a pasted file. An image picked in Clip is handed to Photos as a file, and an image copied without a file (e.g. Copy image in Teams or a browser) also gets one, so a plain Cmd+V into Photos works too. Apps that prefer files over pixels may now paste that copied image as a file.

## [1.47.0] - 2026-10-01

### Added

- Notes on cards: Cmd+N or right-click › Add Note… attaches a one-line note (up to 200 characters) to a card. The note shows at the bottom of the card and is searched like its content, with or without diacritics. Return saves, Esc cancels; saving an empty note removes it. Deleting the card deletes its note.

## [1.46.0] - 2026-10-01

### Added

- Pin cards: Cmd+P or right-click › Pin keeps a card at the top of the picker. Pinned cards show a pin, can be dragged to reorder (with no search or filter active), are never removed by the 30-day limit, the size cap or Clear History, and must be unpinned before they can be deleted. Pinning or unpinning keeps the picker where it is, even with a search active; an unpinned card counts as copied again and goes to the top of the unpinned cards. The picker opens on the newest unpinned card.

## [1.45.2] - 2026-09-30

### Fixed

- A paste blocked by Accessibility is never silent: macOS asks the first time, then every blocked paste explains it with a button to the settings page. The iPhone photo hint (Full Disk Access) shows once per launch instead of once ever.

## [1.45.1] - 2026-09-30

### Changed

- Its menu bar icon is hidden by default on a new install and after Reset to Defaults; turn it on from the Hub. An icon switched on or off from the Hub keeps that choice; one never switched is hidden after this update.

## [1.45.0] - 2026-09-30

### Added

- Supports the Hub's Reset to Defaults: forgets its settings and Launch at Login, keeping its data.

## [1.44.0] - 2026-09-30

## [1.43.0] - 2026-09-30

## [1.42.10] - 2026-09-30

## [1.42.9] - 2026-09-30

## [1.42.8] - 2026-09-30

### Fixed

- Picking several images and pasting them into a terminal app, such as VS Code's integrated
  terminal or Terminal, now pastes every image instead of only the first: when the picker was
  opened from a terminal, Clip also puts the images' file paths on the clipboard as one line of
  text. Picks made from other apps paste exactly as before.

## [1.42.7] - 2026-09-30

## [1.42.6] - 2026-09-30

### Fixed

- An image copied on an iPhone or iPad now pastes straight into apps that need image data,
  such as terminal apps; Clip adds the image to the clipboard next to the file Universal
  Clipboard provides. Clip needs Full Disk Access to read that file and explains this once.

## [1.42.5] - 2026-09-29

## [1.42.4] - 2026-09-29

## [1.42.3] - 2026-09-28

## [1.42.2] - 2026-09-28

## [1.42.1] - 2026-09-28

- Last shared release; this app is versioned on its own from here.
