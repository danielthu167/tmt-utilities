# Security policy

## Reporting a vulnerability

Please **do not open a public issue** for security problems. Report them privately with
GitHub's **"Report a vulnerability"** button on the repository's **Security** tab. If that is
not available, contact the maintainer through their GitHub profile and ask for a private
channel.

Include the affected app and version, your macOS or Windows version, the impact, and the steps to
reproduce. You'll get a reply as soon as possible. This is a small, part-time project, so
please allow a few days. Fixes ship in the next release, and you will be credited unless you
prefer not to be.

## Supported versions

Only the latest release gets security fixes.

## Security model and known limits

These are deliberate design choices, documented so reviewers don't have to rediscover them:

- **No telemetry.** The only connection an app opens on its own is TMT Pulse's optional
  public-IP lookup over HTTPS to `smartconnect.tmtelectronic.com`. It sends no user data and
  can be turned off in Pulse's settings. TMT Term connects to the SSH hosts you choose.
- **Hub ↔ app messaging** uses macOS distributed notifications, which any local process can
  post. A local program could fake an app's icon state or the Mic/Cam indicator on the Hub,
  or change an app's language, which restarts that app when it is idle.
  The messages carry no commands that run code, and payloads are type-checked.
- **Wave → Rec.** Pressing R in TMT Wave's fullscreen view asks TMT Rec to record that screen
  with the same kind of notification. Rec acts on it only while TMT Wave is the frontmost app,
  so another program cannot quietly use Rec's Screen Recording permission. A local program
  could still send the request while Wave is in front, or stop a recording that Wave
  started. Any recording always shows in the menu bar and is saved only on your Mac.
- **Hub ↔ app and Wave → Rec on Windows** use window messages between the apps, which any
  program running as you can send. Such a program can show or hide a TMT app's tray icon and
  stop a recording that Wave started, and it can make Rec record a screen only while a TMT
  Wave window is in the foreground. It cannot fake the Mic/Cam state on the Hub icon or Wave's
  recording badge with a message: those are read back from the window of the installed app,
  found by the path of its exe. A program that runs its own code inside a TMT app could.
- **TMT Term SSH vault.** Passwords and key passphrases are stored in the login Keychain.
  Touch ID is an in-app gate, not a Keychain access control. Code running as your user that
  the Keychain item's access list allows could read the item without Touch ID.
- **TMT Term askpass.** `ssh` asks for secrets through a bundled helper over a Unix socket in
  a private (0700) temporary folder, authenticated with a random per-session token. Host
  names and user names are checked before they reach `ssh`: no spaces, control characters or
  leading `-`, and no shell characters where a jump host command is built. A saved password
  is offered only to the prompt of its own host; a jump host with the same user and host
  name as the target shows the same prompt and would get it.
- **TMT Term host keys** are kept in the app's own `known_hosts`, not `~/.ssh/known_hosts`.
- **TMT Term serial history.** Lines sent from the serial send box are kept in the app's
  preferences as plain text, so do not type a device password there if that matters to you.
- **TMT Term SFTP** downloads are not marked as quarantined, the same as `scp`.
- **TMT Term on Windows.** Sessions and the file browser run the Windows OpenSSH client by full
  path (`System32\OpenSSH\ssh.exe`) with `-F NUL` (your `~/.ssh/config` is not read), a short
  allow-list of environment variables and the app's own `known_hosts` under `%LOCALAPPDATA%`.
  A host name may hold only letters, digits, `.`, `-`, `_` and `:` (a DNS name or an IP
  address; an IPv6 zone such as `%eth0` is not accepted), for the target and for a jump host:
  `ssh` puts the target's name into the jump command line that `cmd.exe` runs.
  The host list is a file there protected with DPAPI for your account; it never holds a
  password. Saved passwords and passphrases are generic entries in Windows Credential Manager:
  any program running as you can read them, and there is no Windows Hello gate. `ssh` asks for
  secrets through the app's own exe over a named pipe that only your account can open, that
  refuses remote clients, where each end checks that the other end is the same exe file, and
  that needs a random per-session token. A saved secret is offered only to the prompt of its
  own host; when a jump host could show a prompt the target's would be taken for (the same
  host name and the same first 30 bytes of the user name), nothing is filled in or saved.
  A typed secret is stored only after `ssh` accepted it: for the file browser when the server
  answers, for a terminal session when it exits normally or stays connected for 20 s without
  asking again. A stored secret the server asks for again is deleted, and so is one whose host,
  port, user, sign-in method or key file you change. A prompt nobody answers within 110 s is
  closed. SFTP downloads carry no Mark of the Web, links are never followed, and a server name
  that Windows cannot use unchanged, or that is shaped like an 8.3 short name (`PASSWO~1.KDB`),
  is skipped, not renamed; an existing local file or folder is only replaced or merged under
  its real name. An upload that replaces a server file is written beside it under a temporary
  name and renamed when complete; if that leftover cannot be removed, the status line says so.
  Serial macros are kept as plain text in the app's registry settings; the send box history
  stays in memory only.
- **TMT Clip** keeps text, links, images and file paths unencrypted in its data folder for up
  to 30 days (pinned items longer). A password copied from a password manager is stored
  encrypted with a key in the login Keychain, or not stored when that setting is off. Clear
  History removes the unpinned items and the image copies made for pasting. On Windows the history is
  unencrypted in `%LOCALAPPDATA%`.
- **TMT Mic** can only mute an input that has a mute or volume control. An input without
  either stays live and is not counted in the muted state the icon shows.
- **TMT Sweep** moves files and folders to the Trash. Two kinds of rows are removed for good,
  and only when you tick them: Keychain items (never ticked for you) and the app's privacy
  permissions (`tccutil reset`). Each leftover path is checked again right before it is
  moved: it must sit inside an allowed folder, and symlinks are rejected. The app bundle
  itself can come from any folder; system apps and symlinked bundles are refused. A leftover
  named after the id of another app installed in an Applications folder is not listed. On Windows the Recycle Bin is used, and
  Windows asks before deleting anything the bin cannot hold. A program is removed only by its own
  registered uninstaller, started when you confirm; the confirmation shows the exact command
  line, and Sweep waits for it to exit and reads nothing from it. What is started is checked
  against an allowlist: either the Windows Installer from the system directory for the
  program's validated product code, or one file that is a full drive-letter path, equals what
  Windows makes of that path, has no trailing dot or space, exists as a regular file (not a
  folder or a reparse point), ends in `.exe` and is not a command shell, a script host or a
  program that runs what its arguments name (`cmd`, `powershell`, `wscript`, `mshta`,
  `rundll32`, `regsvr32`, `msiexec`, `reg`, …). It is started with `CreateProcessW` given that
  path, so Windows does not search for a program, append an extension or look up a file type;
  only when Windows reports that the uninstaller needs an administrator is the same verified
  path handed to the shell for the consent prompt. An unquoted command with spaces is started
  only when exactly one of its prefixes ending in `.exe` is such a file. Everything else is
  refused and Windows Settings is offered instead. Nothing is ticked while the program is still
  installed, and nothing is ever ticked for an app picked or dropped as a file (its name comes
  from the file itself). After an uninstall, only rows named exactly like the program are
  ticked, and not when another installed program has the same name or one that extends it
  (compared without publisher, version, architecture and locale). Leftovers are looked for one
  or two levels below AppData (Roaming, Local, LocalLow), ProgramData and the Start Menu, and
  under `HKCU\Software`; Windows' own folders and keys, Windows components and runtimes, the
  TMT apps' data, reparse points, registry links, data named after another installed program,
  and anything that is, holds or lies in another installed program's folder are never offered.
  A folder with an executable anywhere inside (or too large or too deep to look through) is offered only
  when it is the chosen program's own. Start Menu shortcuts and autostart (`HKCU` Run) entries
  are also listed by what they start, never ticked: anything inside the program's folder when
  that folder is named after the program, otherwise only the program's own executable, and
  never an entry of a TMT app. A program folder is never offered when it is or contains the
  user's or the public profile, Desktop, Documents, Downloads, Pictures, Music, Videos or OneDrive folder
  (wherever they were moved to); a portable app's folder is never ticked. The confirmation
  lists every row. Right before removal the installed programs are read again: if the program
  was installed or uninstalled since the scan, or a ticked row now overlaps an installed
  program, nothing is removed and a new scan is asked for; each row is then checked once more.
  Registry keys and autostart entries are removed for good, after a copy is written to a
  `.reg` file in Documents (if the copy cannot be written, or a key cannot be read completely,
  they are kept). Program icons are read only from fixed local drives, never from a network
  path named by the registry.
- **Private APIs** (temperature, per-app network usage, Snap cursor handling, Break's
  screen-sharing check) are resolved at
  runtime and fail safe when they are missing.
- The apps are not sandboxed. Release builds use the hardened runtime. On Windows the exe
  loads its system DLLs from System32 only.
