// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef SWEEP_WIN_H
#define SWEEP_WIN_H

/* Sweep on Windows: which entries under %APPDATA%, %LOCALAPPDATA% and %PROGRAMDATA%
 * are leftovers of an app, and whether one may be moved to the Recycle Bin.
 * Pure string logic on UTF-8 (the app layer converts from UTF-16); no OS headers. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Shortest app name (in bytes) that may be matched; shorter names such as "go" match nothing. */
#define SWEEP_WIN_MIN_NAME 3

/* 1 when `name` is long enough and not made of separators only. */
int sweep_win_name_is_usable(const char *name);

/* 1 when `entry_name` equals `app_name`, or starts with it followed by a separator
 * (space . - _), ignoring ASCII case. With a usable `publisher` (may be NULL), the
 * "<publisher><sep><app_name>" form matches too. Never a substring match. */
int sweep_win_is_leftover(const char *app_name, const char *publisher, const char *entry_name);

/* 1 only when all hold: `entry_name` is one plain component; `is_symlink` (reparse point)
 * is 0; `root_path` is a drive path ending in \ProgramData, \AppData\Roaming or
 * \AppData\Local; the name matches (sweep_win_is_leftover); neither the root nor the
 * entry lies under \Windows, \Program Files, \Program Files (x86), \ProgramData\Microsoft
 * or \ProgramData\Packages, and the entry is not "Microsoft" or "Windows".
 * This rule is separate from sweep_item_is_removable, which needs 3 path components
 * while C:\ProgramData\<name> has 2. */
int sweep_win_entry_is_removable(const char *root_path, const char *entry_name, int is_symlink,
                                 const char *app_name, const char *publisher);

/* 1 when `path` is `dir` or lies below it, ignoring ASCII case, with '/' and '\' equal and
 * trailing separators of `dir` ignored. A sibling that only shares the prefix ("C:\App2"
 * against "C:\App") is not below it. 0 for NULL or empty arguments. */
int sweep_win_path_is_under(const char *path, const char *dir);

/* Whether a matched entry may be offered as a leftover. An entry that holds programs
 * (`holds_programs`: executables in it, as in %LOCALAPPDATA%\<App> of per-user installs) is
 * some app's install folder: it is offered only when `chosen_exe` (the executable the user
 * picked) lies inside it, i.e. it is the chosen app itself. Other entries are always offered. */
int sweep_win_leftover_is_offered(const char *entry_path, int holds_programs, const char *chosen_exe);
/* ---- Installed programs, nested leftovers, registry and uninstall commands ---- */

typedef enum {
    SWEEP_WIN_MATCH_NONE,
    SWEEP_WIN_MATCH_EXACT,  /* the entry is named exactly like the program */
    SWEEP_WIN_MATCH_PREFIX  /* the program's name, a separator and more: may be another program's */
} SweepWinMatch;

/* 1 for matches that are pre-selected in the UI (EXACT only). */
int sweep_win_match_is_default_checked(SweepWinMatch match);

/* Copies a registry DisplayName without its trailing version and architecture decorations
 * ("Foo 1.2.3 (64-bit)" -> "Foo", "Foo version 2.1" -> "Foo"; "Foo 2" stays). When nothing
 * usable would remain the trimmed input is copied. Returns the length written (0 when `out`
 * is too small or `display` is NULL); `out` is always NUL-terminated when capacity > 0. */
size_t sweep_win_clean_name(const char *display, char *out, size_t capacity);

/* Copies a publisher without its legal suffix ("Acme, Inc." -> "Acme", "Acme LLC" -> "Acme"). */
size_t sweep_win_clean_publisher(const char *publisher, char *out, size_t capacity);

/* 1 when `name` (an install folder or executable name) may be used as a second name of the
 * program: usable and not generic ("bin", "setup", "uninstall", "launcher", "app", ...). */
int sweep_win_alt_name_is_usable(const char *name);

/* 1 when `a` and `b` are the same name ignoring ASCII case (both non-NULL). */
int sweep_win_names_equal(const char *a, const char *b);

/* How one top-level entry of a scan root (a folder, a file or a registry key under
 * HKCU\Software) relates to the program. NONE for an unusable name, an entry that is not one
 * plain component, a reserved name (Microsoft*, Windows*, Temp, Programs, Packages, the TMT
 * apps' own data, ...) and a vendor folder shared by many programs (Google, Adobe, ...). */
SweepWinMatch sweep_win_classify(const char *app_name, const char *publisher, const char *entry_name);

/* 1 when `entry_name` is a folder or key that a language runtime or developer tool shares
 * between its versions and fills with the user's own packages and settings ("Python", "npm",
 * "Docker", ...): listed for a program of that name, never ticked for the user. */
int sweep_win_name_is_shared_tool(const char *entry_name);

/* 1 when `entry_name` is the publisher's own folder (equal ignoring case, publisher usable and
 * not reserved): the scan looks one level inside it, never removes it. */
int sweep_win_is_vendor_dir(const char *publisher, const char *entry_name);

/* How an entry inside the publisher's folder relates to the program: by the program name, or
 * by the name without its leading "<publisher><sep>" ("Google Chrome" in Google\ -> "Chrome"). */
SweepWinMatch sweep_win_classify_in_vendor(const char *app_name, const char *publisher, const char *entry_name);

/* A Start Menu shortcut file: `file_name` must end in .lnk or .url; the rest is classified
 * like sweep_win_classify. */
SweepWinMatch sweep_win_classify_shortcut(const char *app_name, const char *publisher, const char *file_name);

/* 1 when `entry_name` matched `app_name` only because the name of another installed program,
 * `other_name`, extends it and the entry is that program's ("Foo Reader" data while removing
 * "Foo" with "Foo Reader" installed). A leading "<publisher><sep>" is ignored on every name. */
int sweep_win_entry_is_claimed_by(const char *entry_name, const char *app_name, const char *publisher,
                                  const char *other_name);

/* 1 when the program must never be offered: unusable name, a TMT app (name starts with "TMT"
 * or publisher "TMT Electronic"), or a Windows component / shared runtime (Windows*,
 * Microsoft Windows*, Microsoft Edge*, Microsoft Visual C++*, Microsoft .NET*, ...). */
int sweep_win_app_is_protected(const char *app_name, const char *publisher);

/* Final gate before the Recycle Bin, on the full path only. 1 when all hold: `is_reparse` is
 * 0; the path is "X:\..." made of plain components (no "." or "..", no wildcard or reserved
 * character, no trailing dot or space, no 8.3 short name); it is one or two components below
 * X:\ProgramData, <profile>\AppData\{Roaming,Local,LocalLow} or one of the two Start Menu
 * "Programs" folders; the first component below the root is not reserved; a single component
 * is not a shared vendor folder; nothing lies under \Windows or \Program Files. */
int sweep_win_path_is_removable(const char *path, int is_reparse);

/* 1 when `path` may be offered as a program's own folder (a portable app, or what an
 * uninstaller left behind): a plain drive path that is not a drive root, a system folder,
 * a Program Files root or one of its shared folders, a user profile or a folder directly in
 * it, an AppData scan root, or a TMT app's folder. Also used to decide whether an install
 * folder is specific enough to match autostart entries against. */
int sweep_win_app_folder_is_removable(const char *path);

/* 1 when `subkey` (relative to HKEY_CURRENT_USER) is "Software\<a>" or "Software\<a>\<b>"
 * with plain components, <a> not reserved (Microsoft, Classes, Policies, Wow6432Node, TMT, ...)
 * and, without <b>, not a shared vendor key. */
int sweep_win_regkey_is_removable(const char *subkey);

/* 1 for "{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}" (hex digits), a Windows Installer product code. */
int sweep_win_is_guid(const char *text);

/* Finds the executable of a command line: the quoted first argument, else everything up to the
 * first ".exe" that ends an argument, else the first word. Returns 0 when there is none. */
int sweep_win_split_command(const char *command, size_t *exe_start, size_t *exe_length);

/* 1 when the command's executable lies below `dir`. */
int sweep_win_command_is_under(const char *command, const char *dir);

/* ---- Rules that keep a row unticked, or keep it off the list ---- */

/* 1 when a row is ticked when listed: an exact name match without a note, of a program that is
 * no longer installed and was not picked as a file. A picked or dropped executable takes its
 * name from the file itself, which proves nothing: none of its rows is ever ticked. */
int sweep_win_row_is_default_checked(SweepWinMatch match, int has_note, int installed, int picked);

typedef enum {
    SWEEP_WIN_NAME_UNRELATED,
    SWEEP_WIN_NAME_SAME,     /* the other program is called the same */
    SWEEP_WIN_NAME_EXTENDS   /* the other program's name is this one's, a separator and more */
} SweepWinNameRelation;

/* How the name of another installed program relates to this program's. Both names are compared
 * without their version, architecture and locale decorations ("Foo (x64 en-US)", "Foo 1.2"),
 * with and without a leading "<publisher><sep>" of either program ("Mozilla Firefox" and
 * "Firefox" are the SAME; "Firefox Developer Edition" EXTENDS "Mozilla Firefox"). Any relation
 * means the exact matches of this program may be the other's: they are listed as shared. */
SweepWinNameRelation sweep_win_name_relation(const char *name, const char *publisher, const char *other_name,
                                             const char *other_publisher);

/* 1 when one component of `path` is a TMT app's ("TMT", "TMT <more>", com.tmt.utilities...). */
int sweep_win_path_is_tmt(const char *path);

/* 1 when `dir` may be offered as a program folder (sweep_win_app_folder_is_removable) and its
 * last component is an exact match of `app_name` (sweep_win_classify). Only such a folder is
 * the program's as a whole; "D:\Tools" or a vendor's folder is not. */
int sweep_win_dir_is_named_after(const char *dir, const char *app_name, const char *publisher);

/* 1 when `target` (what a shortcut or an autostart entry starts) is the program's: it is
 * `own_exe` (may be NULL), or it lies inside `named_dir` (NULL unless the folder is named
 * after the program). Never for a target inside a TMT app. */
int sweep_win_target_is_programs(const char *target, const char *named_dir, const char *own_exe);

/* The same for an autostart (Run) value: 0 as well when the value is named after a TMT app. */
int sweep_win_run_entry_is_programs(const char *value_name, const char *command, const char *named_dir,
                                    const char *own_exe);

/* 1 when `path` is one of the `known` folders (the user's profile, Desktop, Documents,
 * Downloads, Pictures, Music, Videos, OneDrive; resolved by the app layer, wherever they were
 * moved to) or contains one: never a program's folder. */
int sweep_win_folder_is_user_folder(const char *path, const char *const *known, size_t count);

/* 1 when a row must not be offered or removed because of an installed program's folder: the
 * row is that folder or holds it, or the row lies inside it and the folder is specific enough
 * to be a program's own (sweep_win_app_folder_is_removable). */
int sweep_win_row_conflicts_with_install(const char *row_path, const char *install_dir);

/* ---- Starting an uninstaller: an allowlist ---- */

/* 1 when `path` may be started as an uninstaller: "X:\...\name.exe" with '\' separators only
 * and plain components (no ".", "..", empty component, trailing dot or space, wildcard,
 * quote or other reserved character), and a file name that is not a command shell, a script
 * host or a program that runs what its arguments name (cmd, powershell, wscript, mshta,
 * rundll32, regsvr32, msiexec, reg, ...). The app layer also checks the file itself. */
int sweep_win_uninstaller_path_is_allowed(const char *path);

/* The executables an uninstall command may name, shortest first. A command that starts with a
 * quote has one candidate, the quoted text (the closing quote must be followed by a blank or
 * the end). Otherwise every prefix that ends in ".exe" followed by a blank or the end is one
 * ("C:\Program Files\Foo\un.exe /S" has one, "C:\a.exe b\c.exe" has two). Nothing is ever
 * appended: "C:\Program" or "uninstall" (no ".exe") is not a candidate. Returns 0 when there
 * is no candidate number `index`; `args_start` is where the arguments begin. */
int sweep_win_command_candidate(const char *command, size_t index, size_t *exe_start, size_t *exe_length,
                                size_t *args_start);

/* Which candidate is started, given for each whether it is an allowed, existing file: the only
 * usable one. -1 when there is none, and when two are usable (ambiguous: refused). */
int sweep_win_command_pick(const int *usable, int count);

/* 1 for "X:\<something>": a path on a drive letter, never a UNC or device path. */
int sweep_win_path_is_drive_path(const char *path);

/* ---- Registry export ---- */

/* 1 when the bytes of a REG_SZ value (UTF-16LE) can be written as a quoted string in a .reg
 * file and read back the same: an even length, one terminating NUL, no NUL or control
 * character before it. Anything else is written as hex(1). */
int sweep_win_reg_sz_is_plain(const unsigned char *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
