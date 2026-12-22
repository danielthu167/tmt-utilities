// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>
#include <vector>

extern "C" {
#include "sweep_win.h"
}

namespace tmt {

// One program: an entry of the Uninstall registry keys, or a portable app picked as a file.
struct SweepApp {
    std::wstring id;            // hive, view and key name; empty for a portable app
    std::wstring key_name;      // the Uninstall subkey name (a product code for Windows Installer)
    std::wstring name;          // DisplayName / the executable's product name
    std::wstring publisher;
    std::wstring version;
    std::wstring install_dir;   // no trailing separator; may be empty
    std::wstring icon_path;
    int icon_index = 0;
    std::wstring uninstall;     // the registered command, environment variables expanded
    std::wstring exe_path;      // portable app: the picked executable
    unsigned long long size_bytes = 0;   // EstimatedSize; 0 when unknown
    bool windows_installer = false;      // removed with the Windows Installer by product code
    bool installed = false;     // has an Uninstall entry
    bool listed = false;        // shown in the window (not a component, not protected)
    bool is_protected = false;  // never offered
};

enum class SweepItemKind { Folder, File, Shortcut, RegistryKey, RunEntry, AppFolder };
// Target: a shortcut listed for what it starts, not for its name.
enum class SweepNote { None, Related, SameName, Shared, Target };

// One row of the checklist.
struct SweepItem {
    SweepItemKind kind = SweepItemKind::Folder;
    std::wstring path;      // full path; a key path below HKEY_CURRENT_USER; a Run value name
    std::wstring display;   // what the row shows
    SweepNote note = SweepNote::None;
    bool checked = false;        // ticked when listed
    bool in_select_all = true;   // ticked by "Select all"
    unsigned long long bytes = 0;
};

struct SweepRemoveResult {
    int removed = 0;
    std::vector<std::wstring> failed;    // still there
    std::vector<std::wstring> skipped;   // changed since the scan, or no longer allowed
    std::wstring backup;                 // the saved .reg file, when registry rows were removed
    bool backup_failed = false;          // nothing in the registry was touched
};

// Refused: the registered command names nothing Sweep may start (see SweepResolveUninstaller).
enum class SweepLaunch { Started, NoCommand, Refused, Cancelled, Failed };

// What Uninstall starts: one verified file and the registered arguments.
struct SweepUninstallPlan {
    std::wstring file;           // full path of an existing .exe
    std::wstring parameters;     // as registered
    std::wstring command_line;   // "<file>" <parameters>: shown in the confirmation, then run
};

// Every entry of the Uninstall keys (HKLM 64-bit and 32-bit views, HKCU), sorted by name.
// Components and protected programs are included with `listed` false so their data stays theirs.
std::vector<SweepApp> SweepListInstalled();

// A portable app from its executable. `is_protected` is set for Windows, the TMT apps and
// anything else that must not be cleaned.
SweepApp SweepAppFromExe(const std::wstring &exe_path);

// The target of a .lnk file; empty when it has none. Needs COM on the calling thread.
std::wstring SweepResolveShortcut(const std::wstring &lnk_path);

// What `app` left (or would leave) behind. Slow: walks folders for sizes. Needs COM on the
// calling thread (shortcut targets).
std::vector<SweepItem> SweepScanLeftovers(const SweepApp &app, const std::vector<SweepApp> &all);

// Where the registry copy of `app` would be saved (the user's Documents folder).
std::wstring SweepBackupPath(const SweepApp &app, const std::wstring &label_format);

// Whether the rows may no longer be what the scan saw, given the installed programs as they are
// now: the program was uninstalled or installed again, or a file row is, holds or lies in the
// folder of an installed program. The caller asks for a new scan instead of removing.
bool SweepStateChanged(const SweepApp &app, const std::vector<SweepItem> &items, const std::vector<SweepApp> &installed);

// Removes the given rows: files and folders go to the Recycle Bin, registry rows are saved to
// `backup_path` and then deleted. Every row is checked again right before it is removed, also
// against `installed` (the installed programs as they are now). Slow, and it may show Windows'
// own question: call it off the UI thread, with COM initialised.
SweepRemoveResult SweepRemove(HWND owner, const SweepApp &app, const std::vector<SweepItem> &items,
                              const std::wstring &backup_path, const std::vector<SweepApp> &installed);

// Whether a process runs from the program's folder or from one of the file rows: the program
// has to quit before its files go. Processes this user cannot query are skipped.
bool SweepIsRunning(const SweepApp &app, const std::vector<SweepItem> &items);

// What Uninstall would start. Started: `plan` is filled. Only a file that passes every check
// is started: the Windows Installer from the system directory for a validated product code, or
// the one executable the registered command names that is a full drive-letter path, is what
// Windows makes of that path, exists as a regular file (no folder, no reparse point), ends in
// .exe and is not a shell, a script host or a program that runs what its arguments name. An
// unquoted command with spaces is refused when more than one such file could be meant.
SweepLaunch SweepResolveUninstaller(const SweepApp &app, SweepUninstallPlan &plan);

// Starts the uninstaller, resolved again and only when it is still `confirmed` (what the user
// saw). CreateProcessW with the explicit path; the shell only for the Windows consent prompt.
// On Started, `process` may still be null when Windows gave no handle; otherwise the caller
// closes it.
SweepLaunch SweepStartUninstaller(HWND owner, const SweepApp &app, const SweepUninstallPlan &confirmed, HANDLE *process);

// Whether the program's Uninstall key still exists (one registry open, nothing else).
bool SweepIsRegistered(const SweepApp &app);

// The small icon of an installed program, or null. Read only from a fixed local drive, never
// from a UNC path or a network drive. May be slow: call it off the UI thread. The caller
// destroys the icon.
HICON SweepLoadIcon(const std::wstring &path, int index);

// Selects the item in a File Explorer window.
void SweepReveal(const std::wstring &path);

std::wstring SweepFormatSize(unsigned long long bytes);

} // namespace tmt
