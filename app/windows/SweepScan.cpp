// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SweepScan.h"

#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwchar>
#include <initializer_list>

#include "Strings.h"

namespace tmt {
namespace {

const wchar_t kUninstallKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kUserRoot[] = L"HKEY_CURRENT_USER\\";

bool EqualsNoCase(const std::wstring &a, const std::wstring &b)
{
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) ==
           CSTR_EQUAL;
}

bool EndsWithNoCase(const std::wstring &text, const wchar_t *suffix)
{
    size_t n = wcslen(suffix);
    return text.size() >= n && EqualsNoCase(text.substr(text.size() - n), suffix);
}

// True when `path` equals `dir` or lies below it (the core rule, on UTF-16 input).
bool IsUnder(const std::wstring &path, const std::wstring &dir)
{
    return !dir.empty() && sweep_win_path_is_under(WideToUtf8(path).c_str(), WideToUtf8(dir).c_str()) == 1;
}

bool Overlaps(const std::wstring &a, const std::wstring &b)
{
    return IsUnder(a, b) || IsUnder(b, a);
}

std::wstring KnownFolder(REFKNOWNFOLDERID id)
{
    PWSTR raw = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw)) && raw)
        out = raw;
    CoTaskMemFree(raw);
    return out;
}

// The user's own folders, wherever they were moved to (OneDrive, another drive): never a
// program's folder. Not verified on disk: a redirected folder may sit on a share that is away.
std::vector<std::string> UserFolders()
{
    std::vector<std::string> folders;
    const KNOWNFOLDERID ids[] = { FOLDERID_Profile,   FOLDERID_Desktop, FOLDERID_Documents,     FOLDERID_Downloads,
                                  FOLDERID_Pictures,  FOLDERID_Music,   FOLDERID_Videos,        FOLDERID_SkyDrive,
                                  FOLDERID_Public,    FOLDERID_PublicDesktop, FOLDERID_PublicDocuments };
    for (const KNOWNFOLDERID &id : ids) {
        PWSTR raw = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &raw)) && raw && raw[0])
            folders.push_back(WideToUtf8(raw));
        CoTaskMemFree(raw);
    }
    for (const wchar_t *variable : { L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial" }) {
        wchar_t value[1024];
        DWORD n = GetEnvironmentVariableW(variable, value, 1024);
        if (n > 0 && n < 1024)
            folders.push_back(WideToUtf8(std::wstring(value, n)));
    }
    return folders;
}

bool IsUserFolder(const std::wstring &path, const std::vector<std::string> &folders)
{
    std::vector<const char *> list;
    for (const std::string &folder : folders)
        list.push_back(folder.c_str());
    return sweep_win_folder_is_user_folder(WideToUtf8(path).c_str(), list.data(), list.size()) == 1;
}

// The installed program (other than `self_id`) whose folder a row at `path` would take or sit in.
bool ConflictsWithInstalled(const std::wstring &path, const std::vector<SweepApp> &installed, const std::wstring &self_id)
{
    std::string path8 = WideToUtf8(path);
    for (const SweepApp &other : installed) {
        if (other.install_dir.empty() || (!self_id.empty() && other.id == self_id))
            continue;
        if (sweep_win_row_conflicts_with_install(path8.c_str(), WideToUtf8(other.install_dir).c_str()) == 1)
            return true;
    }
    return false;
}

std::wstring ParentDir(const std::wstring &path)
{
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring LeafName(const std::wstring &path)
{
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring FileStem(const std::wstring &path)
{
    std::wstring name = LeafName(path);
    size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos || dot == 0 ? name : name.substr(0, dot);
}

// The folder this app runs from: never offered, whatever it is called.
std::wstring SelfDir()
{
    wchar_t self[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
    return n > 0 && n < MAX_PATH * 2 ? ParentDir(std::wstring(self, n)) : std::wstring();
}

// Quotes and trailing separators removed, '/' turned into '\'.
std::wstring CleanPath(std::wstring path)
{
    path.erase(std::remove(path.begin(), path.end(), L'"'), path.end());
    std::replace(path.begin(), path.end(), L'/', L'\\');
    while (!path.empty() && (path.back() == L' ' || path.back() == L'\t'))
        path.pop_back();
    while (path.size() > 3 && path.back() == L'\\')
        path.pop_back();
    size_t first = path.find_first_not_of(L" \t");
    return first == std::wstring::npos ? std::wstring() : path.substr(first);
}

// Reads one VERSIONINFO string (ProductName, CompanyName) of an executable.
std::wstring VersionString(const std::wstring &path, const wchar_t *key)
{
    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0)
        return std::wstring();
    std::vector<char> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return std::wstring();
    struct Translation {
        WORD language, code_page;
    } *translations = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID *>(&translations), &bytes) ||
        bytes < sizeof(Translation))
        return std::wstring();
    wchar_t query[96];
    std::swprintf(query, 96, L"\\StringFileInfo\\%04x%04x\\%ls", translations[0].language, translations[0].code_page, key);
    wchar_t *value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID *>(&value), &length) || !value || length == 0)
        return std::wstring();
    return std::wstring(value);
}

// Size of a file or a directory tree; reparse points are not followed.
unsigned long long TreeSize(const std::wstring &path, int depth = 0)
{
    WIN32_FILE_ATTRIBUTE_DATA attr = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr))
        return 0;
    if (attr.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return 0;
    if (!(attr.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return (static_cast<unsigned long long>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
    if (depth > 32)
        return 0;
    unsigned long long total = 0;
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            total += TreeSize(path + L"\\" + fd.cFileName, depth + 1);
        else
            total += (static_cast<unsigned long long>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    return total;
}

// Whether `path` is an executable or a folder with one anywhere inside (a per-user install such
// as %LOCALAPPDATA%\<App>\app-1.2\<App>.exe, or deeper). Reparse points are not followed. The
// search stops after kProgramSearchEntries entries or kProgramSearchDepth levels and then says
// "yes": a folder too large to look through is never offered as plain data.
const int kProgramSearchEntries = 20000;
const int kProgramSearchDepth = 12;

bool HoldsProgramsIn(const std::wstring &dir, int depth, int &budget)
{
    if (depth > kProgramSearchDepth)
        return true;
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE)
        return true;   // cannot list it (access denied): it may hold a program, so never offer it
    bool found = false;
    std::vector<std::wstring> folders;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0 ||
            (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (--budget < 0)
            found = true;
        else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            folders.push_back(fd.cFileName);
        else
            found = EndsWithNoCase(fd.cFileName, L".exe");
    } while (!found && FindNextFileW(find, &fd));
    FindClose(find);
    // Files of every level first: an executable is usually near the top.
    for (size_t i = 0; !found && i < folders.size(); i++)
        found = HoldsProgramsIn(dir + L"\\" + folders[i], depth + 1, budget);
    return found;
}

bool HoldsPrograms(const std::wstring &path)
{
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return EndsWithNoCase(path, L".exe");
    int budget = kProgramSearchEntries;
    return HoldsProgramsIn(path, 0, budget);
}

// Calls f(find data) for every entry of `dir` except "." and "..".
template <typename F> void ForEachEntry(const std::wstring &dir, F &&f)
{
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        if (wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0)
            f(fd);
    } while (FindNextFileW(find, &fd));
    FindClose(find);
}

// ---- Registry helpers ----

// A REG_SZ / REG_EXPAND_SZ value (expanded); empty when missing or of another type.
std::wstring RegString(HKEY key, const wchar_t *name)
{
    std::vector<wchar_t> buffer(512);
    for (;;) {
        DWORD bytes = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
        LSTATUS rc = RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buffer.data(), &bytes);
        if (rc == ERROR_SUCCESS)
            return std::wstring(buffer.data(), wcsnlen(buffer.data(), buffer.size()));
        if (rc != ERROR_MORE_DATA || buffer.size() >= 65536)
            return std::wstring();
        buffer.resize(buffer.size() * 4);
    }
}

DWORD RegDword(HKEY key, const wchar_t *name)
{
    DWORD value = 0, bytes = sizeof(value);
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes) != ERROR_SUCCESS)
        return 0;
    return value;
}

// The names of the subkeys of `key`. False when the list may be incomplete.
bool SubKeyNames(HKEY key, std::vector<std::wstring> &names)
{
    names.clear();
    wchar_t name[256];   // a key name is at most 255 characters
    for (DWORD i = 0;; i++) {
        DWORD length = 256;
        LSTATUS rc = RegEnumKeyExW(key, i, name, &length, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            return true;
        if (rc != ERROR_SUCCESS)
            return false;
        names.emplace_back(name, length);
    }
}

// For listing: whatever could be read.
std::vector<std::wstring> SubKeyNames(HKEY key)
{
    std::vector<std::wstring> names;
    SubKeyNames(key, names);
    return names;
}

// Opens a key below HKEY_CURRENT_USER (or `parent`) as itself: a registry link is opened, not
// followed. False for a missing key and for a link, which is never exported or deleted.
bool OpenPlainKey(HKEY parent, const std::wstring &subkey, REGSAM access, HKEY *key)
{
    *key = nullptr;
    HKEY opened = nullptr;
    if (RegOpenKeyExW(parent, subkey.c_str(), REG_OPTION_OPEN_LINK, access | KEY_QUERY_VALUE, &opened) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    LSTATUS rc = RegQueryValueExW(opened, L"SymbolicLinkValue", nullptr, &type, nullptr, nullptr);
    if (rc != ERROR_FILE_NOT_FOUND) {   // a link (REG_LINK), or something that cannot be told apart from one
        RegCloseKey(opened);
        return false;
    }
    *key = opened;
    return true;
}

// ---- Installed programs ----

// "C:\path\app.exe,3" or "\"C:\path\app.exe\",-101" into a path and an index.
void ParseIcon(const std::wstring &value, std::wstring &path, int &index)
{
    path = value;
    index = 0;
    size_t comma = value.find_last_of(L',');
    if (comma != std::wstring::npos && comma + 1 < value.size()) {
        const wchar_t *digits = value.c_str() + comma + 1;
        wchar_t *end = nullptr;
        long parsed = std::wcstol(digits, &end, 10);
        if (end && *end == L'\0' && end != digits) {
            index = static_cast<int>(parsed);
            path = value.substr(0, comma);
        }
    }
    path = CleanPath(path);
}

void ListFrom(HKEY root, REGSAM view, const wchar_t *tag, const std::wstring &self_dir, const std::wstring &windows_dir,
              std::vector<SweepApp> &out)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, kUninstallKey, 0, KEY_READ | view, &key) != ERROR_SUCCESS)
        return;
    for (const std::wstring &key_name : SubKeyNames(key)) {
        HKEY sub = nullptr;
        if (RegOpenKeyExW(key, key_name.c_str(), 0, KEY_READ | view, &sub) != ERROR_SUCCESS)
            continue;
        SweepApp app;
        app.name = RegString(sub, L"DisplayName");
        if (!app.name.empty()) {
            app.id = std::wstring(tag) + L"\\" + key_name;
            app.key_name = key_name;
            app.publisher = RegString(sub, L"Publisher");
            app.version = RegString(sub, L"DisplayVersion");
            app.install_dir = CleanPath(RegString(sub, L"InstallLocation"));
            app.uninstall = RegString(sub, L"UninstallString");
            if (app.uninstall.empty())
                app.uninstall = RegString(sub, L"QuietUninstallString");
            app.windows_installer = RegDword(sub, L"WindowsInstaller") == 1 &&
                                    sweep_win_is_guid(WideToUtf8(key_name).c_str()) == 1;
            app.size_bytes = static_cast<unsigned long long>(RegDword(sub, L"EstimatedSize")) * 1024ULL;
            ParseIcon(RegString(sub, L"DisplayIcon"), app.icon_path, app.icon_index);
            app.installed = true;

            // Updates and components are part of something else; NoRemove means "not for the user".
            bool component = RegDword(sub, L"SystemComponent") == 1 || !RegString(sub, L"ParentKeyName").empty() ||
                             !RegString(sub, L"ReleaseType").empty();
            bool has_uninstaller = !app.uninstall.empty() || app.windows_installer;
            app.is_protected =
                sweep_win_app_is_protected(WideToUtf8(app.name).c_str(), WideToUtf8(app.publisher).c_str()) == 1 ||
                RegDword(sub, L"NoRemove") == 1 ||
                (!app.install_dir.empty() && (IsUnder(app.install_dir, windows_dir) || Overlaps(app.install_dir, self_dir)));
            app.listed = !component && has_uninstaller && !app.is_protected;
            out.push_back(std::move(app));
        }
        RegCloseKey(sub);
    }
    RegCloseKey(key);
}

// ---- Matching ----

struct Names {
    std::string raw, clean, publisher;   // UTF-8
    std::vector<std::string> alt;        // install folder and executable names
    std::vector<std::string> others;     // names of the other installed programs
    bool shared = false;                 // another installed program has the same name, or one that extends it
    bool picked = false;                 // a file the user picked or dropped: its name proves nothing
};

std::string CleanName(const std::wstring &display)
{
    char clean[512];
    std::string raw = WideToUtf8(display);
    return sweep_win_clean_name(raw.c_str(), clean, sizeof(clean)) > 0 ? std::string(clean) : raw;
}

Names NamesOf(const SweepApp &app, const std::vector<SweepApp> &all)
{
    Names names;
    char clean[512];
    names.raw = WideToUtf8(app.name);
    names.clean = CleanName(app.name);
    names.picked = !app.exe_path.empty();
    const std::string raw_publisher = WideToUtf8(app.publisher);
    if (sweep_win_clean_publisher(WideToUtf8(app.publisher).c_str(), clean, sizeof(clean)) > 0)
        names.publisher = clean;

    std::vector<std::wstring> candidates;
    if (!app.install_dir.empty())
        candidates.push_back(LeafName(app.install_dir));
    if (EndsWithNoCase(app.icon_path, L".exe"))
        candidates.push_back(FileStem(app.icon_path));
    if (!app.exe_path.empty())
        candidates.push_back(FileStem(app.exe_path));
    for (const std::wstring &candidate : candidates) {
        std::string alt = WideToUtf8(candidate);
        if (sweep_win_alt_name_is_usable(alt.c_str()) && !sweep_win_names_equal(alt.c_str(), names.raw.c_str()) &&
            !sweep_win_names_equal(alt.c_str(), names.clean.c_str()))
            names.alt.push_back(std::move(alt));
    }

    for (const SweepApp &other : all) {
        if (other.id == app.id)
            continue;
        std::string other_raw = WideToUtf8(other.name);
        std::string other_clean = CleanName(other.name);
        // "Mozilla Firefox" installed next to a picked firefox.exe, "Firefox Developer Edition"
        // next to "Mozilla Firefox": what is named exactly like this program may be the other's.
        if (sweep_win_name_relation(names.raw.c_str(), raw_publisher.c_str(), other_raw.c_str(),
                                    WideToUtf8(other.publisher).c_str()) != SWEEP_WIN_NAME_UNRELATED)
            names.shared = true;
        if (sweep_win_names_equal(other_clean.c_str(), names.clean.c_str())) {
            names.shared = true;
            continue;
        }
        names.others.push_back(other_raw);
        if (other_clean != other_raw)
            names.others.push_back(std::move(other_clean));
    }
    return names;
}

// What a shortcut or an autostart entry must start to be the program's: anything inside its
// folder when that folder is named after it, otherwise only its own executable.
struct TargetRule {
    std::string named_dir, own_exe;   // UTF-8; empty when there is none
    bool Any() const { return !named_dir.empty() || !own_exe.empty(); }
};

TargetRule TargetRuleOf(const SweepApp &app)
{
    TargetRule rule;
    std::string dir = WideToUtf8(app.install_dir);
    std::string raw = WideToUtf8(app.name), clean = CleanName(app.name);
    char publisher[512] = "";
    sweep_win_clean_publisher(WideToUtf8(app.publisher).c_str(), publisher, sizeof(publisher));
    if (!dir.empty() && (sweep_win_dir_is_named_after(dir.c_str(), raw.c_str(), publisher) == 1 ||
                         sweep_win_dir_is_named_after(dir.c_str(), clean.c_str(), publisher) == 1))
        rule.named_dir = dir;
    if (!app.exe_path.empty())
        rule.own_exe = WideToUtf8(app.exe_path);
    else if (EndsWithNoCase(app.icon_path, L".exe") && !dir.empty() &&
             sweep_win_app_folder_is_removable(dir.c_str()) == 1 && IsUnder(app.icon_path, app.install_dir))
        rule.own_exe = WideToUtf8(app.icon_path);
    return rule;
}

enum class Place { Top, TopShortcut, Vendor };

struct Verdict {
    SweepWinMatch match = SWEEP_WIN_MATCH_NONE;
    SweepNote note = SweepNote::None;
};

// `entry` is a name in a scan root (Top), a shortcut file name there (TopShortcut), or a name
// inside the publisher's folder (Vendor; shortcuts without their extension).
Verdict Classify(const Names &names, const std::string &entry, Place place)
{
    const char *publisher = names.publisher.empty() ? nullptr : names.publisher.c_str();
    auto one = [&](const std::string &name) {
        switch (place) {
        case Place::TopShortcut:
            return sweep_win_classify_shortcut(name.c_str(), publisher, entry.c_str());
        case Place::Vendor:
            return sweep_win_classify_in_vendor(name.c_str(), publisher, entry.c_str());
        default:
            return sweep_win_classify(name.c_str(), publisher, entry.c_str());
        }
    };
    Verdict verdict;
    SweepWinMatch by_raw = one(names.raw);
    SweepWinMatch by_clean = names.clean == names.raw ? SWEEP_WIN_MATCH_NONE : one(names.clean);
    if (by_raw == SWEEP_WIN_MATCH_EXACT || by_clean == SWEEP_WIN_MATCH_EXACT) {
        verdict.match = SWEEP_WIN_MATCH_EXACT;
        bool shared_tool = place != Place::TopShortcut && sweep_win_name_is_shared_tool(entry.c_str()) == 1;
        verdict.note = names.shared || shared_tool ? SweepNote::Shared : SweepNote::None;
        return verdict;
    }
    if (by_raw == SWEEP_WIN_MATCH_PREFIX || by_clean == SWEEP_WIN_MATCH_PREFIX) {
        verdict.match = SWEEP_WIN_MATCH_PREFIX;
        verdict.note = SweepNote::Related;
        return verdict;
    }
    for (const std::string &alt : names.alt) {
        if (one(alt) != SWEEP_WIN_MATCH_EXACT)
            continue;
        verdict.match = SWEEP_WIN_MATCH_EXACT;   // listed, never ticked: only the folder name says so
        verdict.note = SweepNote::SameName;
        return verdict;
    }
    return verdict;
}

// The entry belongs to another installed program: one whose name extends this one's, or one
// that is called exactly like the entry.
bool Claimed(const Names &names, const std::string &entry)
{
    const char *publisher = names.publisher.empty() ? nullptr : names.publisher.c_str();
    for (const std::string &other : names.others) {
        if (sweep_win_names_equal(other.c_str(), entry.c_str()) ||
            sweep_win_entry_is_claimed_by(entry.c_str(), names.raw.c_str(), publisher, other.c_str()) ||
            sweep_win_entry_is_claimed_by(entry.c_str(), names.clean.c_str(), publisher, other.c_str()))
            return true;
        for (const std::string &alt : names.alt)
            if (sweep_win_entry_is_claimed_by(entry.c_str(), alt.c_str(), publisher, other.c_str()))
                return true;
    }
    return false;
}

// "Foo.lnk" -> "Foo"; false when the file is not a shortcut.
bool ShortcutStem(const std::wstring &file_name, std::wstring &stem)
{
    if (!EndsWithNoCase(file_name, L".lnk") && !EndsWithNoCase(file_name, L".url"))
        return false;
    stem = file_name.substr(0, file_name.size() - 4);
    return !stem.empty();
}

struct Scan {
    const SweepApp &app;
    const std::vector<SweepApp> &all;
    Names names;
    std::wstring self_dir;
    TargetRule rule;
    std::vector<std::string> user_folders;
    bool dir_is_specific = false;   // the install folder has the shape of a program's own folder
    std::vector<SweepItem> items;
};

bool DefaultChecked(const Scan &scan, const Verdict &verdict)
{
    // While the program is installed nothing is ticked (its own uninstaller goes first), and
    // nothing is ever ticked for a file the user picked.
    return sweep_win_row_is_default_checked(verdict.match, verdict.note != SweepNote::None ? 1 : 0,
                                            scan.app.installed ? 1 : 0, scan.names.picked ? 1 : 0) == 1;
}

void AddFile(Scan &scan, const std::wstring &full, DWORD attributes, const Verdict &verdict, bool start_menu)
{
    std::string full8 = WideToUtf8(full);
    if (!sweep_win_path_is_removable(full8.c_str(), (attributes & FILE_ATTRIBUTE_REPARSE_POINT) ? 1 : 0))
        return;
    if (!scan.self_dir.empty() && Overlaps(full, scan.self_dir))
        return;
    // One of the user's own folders, or a row that would take another installed program with it.
    if (IsUserFolder(full, scan.user_folders) || ConflictsWithInstalled(full, scan.all, scan.app.id))
        return;
    if (scan.app.installed) {
        // What the installed program still runs from is its uninstaller's business.
        if (!scan.app.install_dir.empty() && Overlaps(full, scan.app.install_dir))
            return;
        if (sweep_win_command_is_under(WideToUtf8(scan.app.uninstall).c_str(), full8.c_str()))
            return;
    }
    // A data folder that holds programs is some program's install folder: it is offered only
    // when it is this program's own (and then only once its uninstaller is done, see above).
    if (!start_menu) {
        const std::wstring &chosen = scan.app.exe_path.empty() ? scan.app.install_dir : scan.app.exe_path;
        if (!sweep_win_leftover_is_offered(full8.c_str(), HoldsPrograms(full) ? 1 : 0, WideToUtf8(chosen).c_str()))
            return;
    }
    SweepItem item;
    bool is_dir = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    item.kind = start_menu ? SweepItemKind::Shortcut : (is_dir ? SweepItemKind::Folder : SweepItemKind::File);
    item.path = full;
    item.display = full;
    item.note = verdict.note;
    item.checked = DefaultChecked(scan, verdict);
    item.bytes = TreeSize(full);
    scan.items.push_back(std::move(item));
}

// One entry of a scan root or of the publisher's folder inside it.
Verdict EntryVerdict(Scan &scan, const std::wstring &full, const WIN32_FIND_DATAW &fd, bool start_menu, bool in_vendor)
{
    bool is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    std::wstring name = fd.cFileName;
    Verdict verdict;
    if (start_menu && !is_dir) {
        std::wstring stem;
        if (!ShortcutStem(name, stem))
            return verdict;
        verdict = in_vendor ? Classify(scan.names, WideToUtf8(stem), Place::Vendor)
                            : Classify(scan.names, WideToUtf8(name), Place::TopShortcut);
        if (verdict.match != SWEEP_WIN_MATCH_NONE && Claimed(scan.names, WideToUtf8(stem)))
            verdict = Verdict();
        // A shortcut that starts the program is listed whatever it is called, and never ticked:
        // what it points to says less than its name.
        if (verdict.match == SWEEP_WIN_MATCH_NONE && scan.rule.Any() && EndsWithNoCase(name, L".lnk")) {
            std::wstring target = SweepResolveShortcut(full);
            if (!target.empty() && sweep_win_target_is_programs(WideToUtf8(target).c_str(), scan.rule.named_dir.c_str(),
                                                                scan.rule.own_exe.c_str()) == 1) {
                verdict.match = SWEEP_WIN_MATCH_EXACT;
                verdict.note = SweepNote::Target;
            }
        }
        return verdict;
    }
    std::string name8 = WideToUtf8(name);
    verdict = Classify(scan.names, name8, in_vendor ? Place::Vendor : Place::Top);
    if (verdict.match != SWEEP_WIN_MATCH_NONE && Claimed(scan.names, name8))
        verdict = Verdict();
    return verdict;
}

void ScanRoot(Scan &scan, const std::wstring &root, bool start_menu)
{
    if (root.empty())
        return;
    ForEachEntry(root, [&](const WIN32_FIND_DATAW &fd) {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            return;
        std::wstring full = root + L"\\" + fd.cFileName;
        Verdict verdict = EntryVerdict(scan, full, fd, start_menu, false);
        if (verdict.match != SWEEP_WIN_MATCH_NONE) {
            AddFile(scan, full, fd.dwFileAttributes, verdict, start_menu);
            return;
        }
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || scan.names.publisher.empty() ||
            !sweep_win_is_vendor_dir(scan.names.publisher.c_str(), WideToUtf8(fd.cFileName).c_str()))
            return;
        ForEachEntry(full, [&](const WIN32_FIND_DATAW &inner) {
            if (inner.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                return;
            std::wstring inner_full = full + L"\\" + inner.cFileName;
            Verdict inner_verdict = EntryVerdict(scan, inner_full, inner, start_menu, true);
            if (inner_verdict.match != SWEEP_WIN_MATCH_NONE)
                AddFile(scan, inner_full, inner.dwFileAttributes, inner_verdict, start_menu);
        });
    });
}

void AddKey(Scan &scan, const std::wstring &subkey, const Verdict &verdict)
{
    if (!sweep_win_regkey_is_removable(WideToUtf8(subkey).c_str()))
        return;
    HKEY key = nullptr;
    if (!OpenPlainKey(HKEY_CURRENT_USER, subkey, KEY_READ, &key))
        return;   // a registry link: it stands for a key somewhere else
    RegCloseKey(key);
    SweepItem item;
    item.kind = SweepItemKind::RegistryKey;
    item.path = subkey;
    item.display = kUserRoot + subkey;
    item.note = verdict.note;
    item.checked = DefaultChecked(scan, verdict);
    scan.items.push_back(std::move(item));
}

// Per-user settings keys: HKCU\Software\<program> and HKCU\Software\<publisher>\<program>.
void ScanRegistry(Scan &scan)
{
    HKEY software = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software", 0, KEY_READ, &software) != ERROR_SUCCESS)
        return;
    for (const std::wstring &name : SubKeyNames(software)) {
        std::string name8 = WideToUtf8(name);
        Verdict verdict = Classify(scan.names, name8, Place::Top);
        if (verdict.match != SWEEP_WIN_MATCH_NONE) {
            if (!Claimed(scan.names, name8))
                AddKey(scan, L"Software\\" + name, verdict);
            continue;
        }
        if (scan.names.publisher.empty() || !sweep_win_is_vendor_dir(scan.names.publisher.c_str(), name8.c_str()))
            continue;
        HKEY vendor = nullptr;
        if (RegOpenKeyExW(software, name.c_str(), 0, KEY_READ, &vendor) != ERROR_SUCCESS)
            continue;
        for (const std::wstring &inner : SubKeyNames(vendor)) {
            std::string inner8 = WideToUtf8(inner);
            Verdict inner_verdict = Classify(scan.names, inner8, Place::Vendor);
            if (inner_verdict.match != SWEEP_WIN_MATCH_NONE && !Claimed(scan.names, inner8))
                AddKey(scan, L"Software\\" + name + L"\\" + inner, inner_verdict);
        }
        RegCloseKey(vendor);
    }
    RegCloseKey(software);
}

// Names of the HKCU Run values, with their (expanded) commands.
std::vector<std::pair<std::wstring, std::wstring>> RunEntries()
{
    std::vector<std::pair<std::wstring, std::wstring>> entries;
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &run) != ERROR_SUCCESS)
        return entries;
    std::vector<wchar_t> name(16384);
    for (DWORD i = 0;; i++) {
        DWORD length = static_cast<DWORD>(name.size());
        DWORD type = 0;
        LSTATUS rc = RegEnumValueW(run, i, name.data(), &length, nullptr, &type, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        if (length == 0 || (type != REG_SZ && type != REG_EXPAND_SZ))
            continue;
        std::wstring value_name(name.data(), length);
        std::wstring command = RegString(run, value_name.c_str());
        if (!command.empty())
            entries.emplace_back(std::move(value_name), std::move(command));
    }
    RegCloseKey(run);
    return entries;
}

// Autostart entries that start the program (see TargetRule). Never ticked, never a TMT app's.
void ScanRun(Scan &scan)
{
    if (!scan.rule.Any())
        return;
    for (const auto &entry : RunEntries()) {
        if (sweep_win_run_entry_is_programs(WideToUtf8(entry.first).c_str(), WideToUtf8(entry.second).c_str(),
                                            scan.rule.named_dir.c_str(), scan.rule.own_exe.c_str()) != 1)
            continue;
        SweepItem item;
        item.kind = SweepItemKind::RunEntry;
        item.path = entry.first;
        item.display = entry.first + L"  \u2192  " + entry.second;
        item.checked = false;
        scan.items.push_back(std::move(item));
    }
}

// The program's own folder: a portable app's, or what an uninstaller left of it.
void ScanAppFolder(Scan &scan)
{
    const std::wstring &dir = scan.app.install_dir;
    if (scan.app.installed || dir.empty() || !scan.dir_is_specific)
        return;
    DWORD attributes = GetFileAttributesW(dir.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return;
    if (!scan.self_dir.empty() && Overlaps(dir, scan.self_dir))
        return;
    // Desktop, Documents, Downloads, OneDrive (wherever they are) and anything around them, and
    // a folder with another installed program in it (a launcher with its games): never offered.
    if (IsUserFolder(dir, scan.user_folders) || ConflictsWithInstalled(dir, scan.all, scan.app.id))
        return;
    // Ticked only for a program that was uninstalled, and only when the folder is named exactly
    // like it: any other folder may hold more (a "Tools" folder with several portable apps). A
    // portable app's folder is never ticked, not even by "Select all": it may be a source tree.
    std::string leaf = WideToUtf8(LeafName(dir));
    Verdict verdict = Classify(scan.names, leaf, Place::Top);
    bool exact = verdict.match == SWEEP_WIN_MATCH_EXACT && verdict.note == SweepNote::None &&
                 !Claimed(scan.names, leaf) && DefaultChecked(scan, verdict);
    SweepItem item;
    item.kind = SweepItemKind::AppFolder;
    item.path = dir;
    item.display = dir;
    item.note = exact ? SweepNote::None : SweepNote::Related;
    item.checked = exact;
    item.in_select_all = exact;
    item.bytes = TreeSize(dir);
    scan.items.push_back(std::move(item));
}

// ---- Removal ----

// A file row is still what the scan saw and still allowed.
bool FileStillRemovable(const SweepItem &item, const std::wstring &self_dir, const std::vector<std::string> &user_folders,
                        const std::vector<SweepApp> &installed, const std::wstring &self_id)
{
    if (IsUserFolder(item.path, user_folders) || ConflictsWithInstalled(item.path, installed, self_id))
        return false;
    DWORD attributes = GetFileAttributesW(item.path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    std::string path8 = WideToUtf8(item.path);
    if (item.kind == SweepItemKind::AppFolder) {
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || !sweep_win_app_folder_is_removable(path8.c_str()))
            return false;
    } else if (!sweep_win_path_is_removable(path8.c_str(), 0)) {
        return false;
    }
    // The path names the entry itself (no "..", no relative part) and its folder is a real one.
    wchar_t full[1024];
    DWORD n = GetFullPathNameW(item.path.c_str(), 1024, full, nullptr);
    if (n == 0 || n >= 1024 || !EqualsNoCase(full, item.path))
        return false;
    DWORD parent = GetFileAttributesW(ParentDir(item.path).c_str());
    if (parent == INVALID_FILE_ATTRIBUTES || (parent & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    return self_dir.empty() || !Overlaps(item.path, self_dir);
}

bool MoveToRecycleBin(HWND owner, const std::wstring &path)
{
    std::wstring list = path;   // SHFileOperationW wants a double-NUL-terminated list
    list.push_back(L'\0');
    list.push_back(L'\0');
    SHFILEOPSTRUCTW op = {};
    op.hwnd = owner;
    op.wFunc = FO_DELETE;
    op.pFrom = list.c_str();
    // FOF_WANTNUKEWARNING: Windows asks before it deletes for good what the Recycle Bin cannot hold.
    op.fFlags = FOF_ALLOWUNDO | FOF_WANTNUKEWARNING | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    int rc = SHFileOperationW(&op);
    return rc == 0 && !op.fAnyOperationsAborted && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
}

void AppendEscaped(std::wstring &out, const wchar_t *text, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        if (text[i] == L'\\' || text[i] == L'"')
            out.push_back(L'\\');
        out.push_back(text[i]);
    }
}

// One value in the .reg file format.
void AppendValue(std::wstring &out, const std::wstring &name, DWORD type, const BYTE *data, DWORD size)
{
    if (name.empty()) {
        out += L"@";
    } else {
        out += L"\"";
        AppendEscaped(out, name.c_str(), name.size());
        out += L"\"";
    }
    out += L"=";
    if (type == REG_SZ && sweep_win_reg_sz_is_plain(data, size) == 1) {
        // Exactly one terminating NUL and nothing a quoted string cannot hold; anything else
        // (an embedded NUL, no terminator, an odd length) goes out as hex(1) below, byte for byte.
        const wchar_t *text = reinterpret_cast<const wchar_t *>(data);
        out += L"\"";
        AppendEscaped(out, text, size / sizeof(wchar_t) - 1);
        out += L"\"";
    } else if (type == REG_DWORD && size == sizeof(DWORD)) {
        DWORD value = 0;
        memcpy(&value, data, sizeof(value));
        wchar_t text[24];
        std::swprintf(text, 24, L"dword:%08lx", value);
        out += text;
    } else {
        wchar_t text[24];
        if (type == REG_BINARY)
            out += L"hex:";
        else {
            std::swprintf(text, 24, L"hex(%lx):", type);
            out += text;
        }
        for (DWORD i = 0; i < size; i++) {
            std::swprintf(text, 24, i == 0 ? L"%02x" : L",%02x", data[i]);
            out += text;
        }
    }
    out += L"\r\n";
}

// Appends a key with all its values and subkeys. False when any part could not be read.
bool ExportKey(const std::wstring &subkey, std::wstring &out, int depth)
{
    HKEY key = nullptr;
    if (depth > 64 || !OpenPlainKey(HKEY_CURRENT_USER, subkey, KEY_READ, &key))
        return false;   // missing, unreadable, or a registry link (anywhere in the tree: the row is kept)
    DWORD max_data = 0;
    bool ok = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &max_data,
                               nullptr, nullptr) == ERROR_SUCCESS;
    out += L"[";
    out += kUserRoot;
    out += subkey + L"]\r\n";
    std::vector<wchar_t> name(16384);
    std::vector<BYTE> data(static_cast<size_t>(max_data) + 2);
    for (DWORD i = 0; ok; i++) {
        DWORD length = static_cast<DWORD>(name.size());
        DWORD size = static_cast<DWORD>(data.size());
        DWORD type = 0;
        LSTATUS rc = RegEnumValueW(key, i, name.data(), &length, nullptr, &type, data.data(), &size);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS) {
            ok = false;
            break;
        }
        AppendValue(out, std::wstring(name.data(), length), type, data.data(), size);
    }
    out += L"\r\n";
    std::vector<std::wstring> children;
    ok = ok && SubKeyNames(key, children);   // an incomplete list would save less than is deleted
    RegCloseKey(key);
    for (const std::wstring &child : children) {
        if (!ok)
            break;
        ok = ExportKey(subkey + L"\\" + child, out, depth + 1);
    }
    return ok;
}

// Deletes a key that ExportKey saved, level by level: every key is opened as itself, and a
// registry link (or a key that cannot be listed) stops the deletion instead of being followed.
LSTATUS DeleteKeyTree(const std::wstring &subkey, int depth)
{
    HKEY key = nullptr;
    if (depth > 64 || !OpenPlainKey(HKEY_CURRENT_USER, subkey, KEY_ENUMERATE_SUB_KEYS, &key))
        return ERROR_ACCESS_DENIED;
    std::vector<std::wstring> children;
    bool listed = SubKeyNames(key, children);
    RegCloseKey(key);
    if (!listed)
        return ERROR_ACCESS_DENIED;
    for (const std::wstring &child : children) {
        LSTATUS rc = DeleteKeyTree(subkey + L"\\" + child, depth + 1);
        if (rc != ERROR_SUCCESS)
            return rc;
    }
    return RegDeleteKeyW(HKEY_CURRENT_USER, subkey.c_str());
}

// The command of one Run value, read again; empty when it is gone.
std::wstring RunCommand(const std::wstring &value_name)
{
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &run) != ERROR_SUCCESS)
        return std::wstring();
    std::wstring command = RegString(run, value_name.c_str());
    RegCloseKey(run);
    return command;
}

bool WriteBackup(const std::wstring &path, const std::wstring &body)
{
    std::wstring text = L"\uFEFFWindows Registry Editor Version 5.00\r\n\r\n" + body;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t)), written = 0;
    bool ok = WriteFile(file, text.data(), bytes, &written, nullptr) && written == bytes && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok)
        DeleteFileW(path.c_str());   // our own half-written file, never the user's data
    return ok;
}

// `path` names one existing regular file, exactly as written: it is what Windows makes of it
// (no relative part, no trailing dot or space dropped) and neither a folder nor a reparse point.
bool IsPlainFile(const std::wstring &path)
{
    wchar_t full[1024];
    DWORD n = GetFullPathNameW(path.c_str(), 1024, full, nullptr);
    if (n == 0 || n >= 1024 || path != std::wstring(full, n))
        return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE));
}

// Programs that register no InstallLocation: the folder of their icon or uninstaller, taken
// only when it is named after the program (never a shared or system folder). Nothing on disk
// is touched here: this runs for every program when the list is read.
std::wstring GuessInstallDir(const SweepApp &app)
{
    std::vector<std::wstring> candidates;
    if (EndsWithNoCase(app.icon_path, L".exe"))
        candidates.push_back(ParentDir(app.icon_path));
    if (!app.windows_installer) {
        std::string command = WideToUtf8(app.uninstall);
        size_t start = 0, length = 0, args = 0;
        for (size_t i = 0; i < 8 && sweep_win_command_candidate(command.c_str(), i, &start, &length, &args); i++) {
            std::string exe = command.substr(start, length);
            if (sweep_win_uninstaller_path_is_allowed(exe.c_str()) == 1)
                candidates.push_back(ParentDir(Utf8ToWide(exe.c_str())));
        }
    }
    std::string raw = WideToUtf8(app.name), clean = CleanName(app.name);
    char publisher[512] = "";
    sweep_win_clean_publisher(WideToUtf8(app.publisher).c_str(), publisher, sizeof(publisher));
    for (const std::wstring &dir : candidates) {
        if (dir.empty() || !sweep_win_app_folder_is_removable(WideToUtf8(dir).c_str()))
            continue;
        std::string leaf = WideToUtf8(LeafName(dir));
        if (sweep_win_classify(raw.c_str(), publisher, leaf.c_str()) != SWEEP_WIN_MATCH_NONE ||
            sweep_win_classify(clean.c_str(), publisher, leaf.c_str()) != SWEEP_WIN_MATCH_NONE)
            return dir;
    }
    return std::wstring();
}

// One Run value exactly as stored (type and data), in the .reg file format.
bool AppendRunValue(const std::wstring &value_name, std::wstring &out)
{
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &run) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, size = 0;
    bool ok = RegQueryValueExW(run, value_name.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
    std::vector<BYTE> data(static_cast<size_t>(size) + 2);
    ok = ok && RegQueryValueExW(run, value_name.c_str(), nullptr, &type, data.data(), &size) == ERROR_SUCCESS;
    RegCloseKey(run);
    if (ok)
        AppendValue(out, value_name, type, data.data(), size);
    return ok;
}

} // namespace

std::wstring SweepFormatSize(unsigned long long bytes)
{
    wchar_t text[32];
    if (bytes < 1024ULL)
        std::swprintf(text, 32, L"%llu B", bytes);
    else if (bytes < 1024ULL * 1024)
        std::swprintf(text, 32, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    else if (bytes < 1024ULL * 1024 * 1024)
        std::swprintf(text, 32, L"%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else
        std::swprintf(text, 32, L"%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return text;
}

std::vector<SweepApp> SweepListInstalled()
{
    std::vector<SweepApp> found;
    std::wstring self_dir = SelfDir();
    std::wstring windows_dir = KnownFolder(FOLDERID_Windows);
    ListFrom(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"HKLM64", self_dir, windows_dir, found);
    ListFrom(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"HKLM32", self_dir, windows_dir, found);
    ListFrom(HKEY_CURRENT_USER, 0, L"HKCU", self_dir, windows_dir, found);

    // The same program is often registered in two views: keep the first of each name + version.
    std::vector<SweepApp> apps;
    for (SweepApp &app : found) {
        bool duplicate = false;
        for (const SweepApp &kept : apps) {
            if (EqualsNoCase(kept.name, app.name) && EqualsNoCase(kept.version, app.version)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            apps.push_back(std::move(app));
    }
    for (SweepApp &app : apps)
        if (app.install_dir.empty())
            app.install_dir = GuessInstallDir(app);
    std::sort(apps.begin(), apps.end(),
              [](const SweepApp &a, const SweepApp &b) { return lstrcmpiW(a.name.c_str(), b.name.c_str()) < 0; });
    return apps;
}

SweepApp SweepAppFromExe(const std::wstring &exe_path)
{
    SweepApp app;
    app.exe_path = exe_path;
    app.icon_path = exe_path;
    app.install_dir = ParentDir(exe_path);
    app.name = VersionString(exe_path, L"ProductName");
    if (app.name.empty())
        app.name = FileStem(exe_path);
    app.publisher = VersionString(exe_path, L"CompanyName");
    app.version = VersionString(exe_path, L"ProductVersion");

    // Windows itself, a Program Files root (not an app inside it), the TMT apps and this one.
    const std::wstring program_files[] = { KnownFolder(FOLDERID_ProgramFiles), KnownFolder(FOLDERID_ProgramFilesX86) };
    bool in_root = false;
    for (const std::wstring &root : program_files)
        in_root = in_root || (!root.empty() && EqualsNoCase(app.install_dir, root));
    std::wstring self_dir = SelfDir();
    app.is_protected = in_root || IsUnder(exe_path, KnownFolder(FOLDERID_Windows)) ||
                       (!self_dir.empty() && Overlaps(app.install_dir, self_dir)) ||
                       sweep_win_app_is_protected(WideToUtf8(app.name).c_str(), WideToUtf8(app.publisher).c_str()) == 1;
    return app;
}

std::wstring SweepResolveShortcut(const std::wstring &lnk_path)
{
    std::wstring target;
    IShellLinkW *link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
        return target;
    IPersistFile *file = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
        // Load only: Resolve() could search the disks or ask the user for a missing target.
        if (SUCCEEDED(file->Load(lnk_path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE))) {
            wchar_t path[MAX_PATH * 2];
            if (SUCCEEDED(link->GetPath(path, MAX_PATH * 2, nullptr, 0)) && path[0])
                target = CleanPath(path);
        }
        file->Release();
    }
    link->Release();
    return target;
}

std::vector<SweepItem> SweepScanLeftovers(const SweepApp &app, const std::vector<SweepApp> &all)
{
    Scan scan = { app, all, NamesOf(app, all), SelfDir(), TargetRuleOf(app), UserFolders(), false, {} };
    if (app.is_protected)
        return {};
    scan.dir_is_specific =
        !app.install_dir.empty() && sweep_win_app_folder_is_removable(WideToUtf8(app.install_dir).c_str()) == 1;

    ScanAppFolder(scan);
    const KNOWNFOLDERID data_roots[] = { FOLDERID_RoamingAppData, FOLDERID_LocalAppData, FOLDERID_LocalAppDataLow,
                                         FOLDERID_ProgramData };
    for (const KNOWNFOLDERID &id : data_roots)
        ScanRoot(scan, KnownFolder(id), false);
    ScanRoot(scan, KnownFolder(FOLDERID_Programs), true);
    ScanRoot(scan, KnownFolder(FOLDERID_CommonPrograms), true);
    ScanRegistry(scan);
    ScanRun(scan);

    // A row inside another listed row (the program folder holding its own data) would be removed twice.
    std::vector<SweepItem> items;
    for (const SweepItem &item : scan.items) {
        bool nested = false;
        if (item.kind != SweepItemKind::RegistryKey && item.kind != SweepItemKind::RunEntry)
            for (const SweepItem &outer : scan.items)
                nested = nested || (outer.kind == SweepItemKind::AppFolder && &outer != &item && IsUnder(item.path, outer.path));
        if (!nested)
            items.push_back(item);
    }
    return items;
}

std::wstring SweepBackupPath(const SweepApp &app, const std::wstring &label_format)
{
    std::wstring documents = KnownFolder(FOLDERID_Documents);
    if (documents.empty())
        return std::wstring();
    std::wstring name = app.name.substr(0, 60);
    for (wchar_t &c : name)
        if (c < 0x20 || wcschr(L"<>:\"/\\|?*%", c) != nullptr)
            c = L'_';
    while (!name.empty() && (name.back() == L'.' || name.back() == L' '))
        name.pop_back();
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t stamp[32];
    std::swprintf(stamp, 32, L"%04u%02u%02u-%02u%02u%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
                  now.wSecond);
    wchar_t label[256];
    if (std::swprintf(label, 256, label_format.c_str(), name.c_str(), stamp) < 0)
        return std::wstring();
    return documents + L"\\" + label + L".reg";
}

bool SweepStateChanged(const SweepApp &app, const std::vector<SweepItem> &items, const std::vector<SweepApp> &installed)
{
    if (!app.id.empty()) {
        bool registered = false;
        for (const SweepApp &other : installed)
            registered = registered || other.id == app.id;
        if (registered != app.installed)
            return true;   // uninstalled, or installed again, since the scan
    }
    const std::wstring self_id = app.installed ? app.id : std::wstring();
    for (const SweepItem &item : items)
        if (item.kind != SweepItemKind::RegistryKey && item.kind != SweepItemKind::RunEntry &&
            ConflictsWithInstalled(item.path, installed, self_id))
            return true;
    return false;
}

SweepRemoveResult SweepRemove(HWND owner, const SweepApp &app, const std::vector<SweepItem> &items,
                              const std::wstring &backup_path, const std::vector<SweepApp> &installed)
{
    SweepRemoveResult result;
    std::wstring self_dir = SelfDir();
    const TargetRule rule = TargetRuleOf(app);
    const std::vector<std::string> user_folders = UserFolders();
    const std::wstring self_id = app.installed ? app.id : std::wstring();

    // Registry rows first: they are saved to one file, and none is deleted unless it was saved.
    std::vector<const SweepItem *> registry;
    std::wstring body, run_section;
    for (const SweepItem &item : items) {
        if (item.kind == SweepItemKind::RegistryKey) {
            std::wstring section;
            if (!sweep_win_regkey_is_removable(WideToUtf8(item.path).c_str()) || !ExportKey(item.path, section, 0)) {
                result.skipped.push_back(item.display);
                continue;
            }
            body += section;
            registry.push_back(&item);
        } else if (item.kind == SweepItemKind::RunEntry) {
            std::wstring command = RunCommand(item.path);
            if (command.empty() ||
                sweep_win_run_entry_is_programs(WideToUtf8(item.path).c_str(), WideToUtf8(command).c_str(),
                                                rule.named_dir.c_str(), rule.own_exe.c_str()) != 1 ||
                !AppendRunValue(item.path, run_section)) {
                result.skipped.push_back(item.display);
                continue;
            }
            registry.push_back(&item);
        }
    }
    if (!run_section.empty())
        body += std::wstring(L"[") + kUserRoot + kRunKey + L"]\r\n" + run_section + L"\r\n";
    if (!registry.empty()) {
        if (backup_path.empty() || !WriteBackup(backup_path, body)) {
            result.backup_failed = true;
            for (const SweepItem *item : registry)
                result.failed.push_back(item->display);
        } else {
            result.backup = backup_path;
            for (const SweepItem *item : registry) {
                LSTATUS rc;
                if (item->kind == SweepItemKind::RegistryKey) {
                    rc = DeleteKeyTree(item->path, 0);
                } else {
                    rc = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, item->path.c_str());
                }
                if (rc == ERROR_SUCCESS)
                    result.removed++;
                else
                    result.failed.push_back(item->display);
            }
        }
    }

    for (const SweepItem &item : items) {
        if (item.kind == SweepItemKind::RegistryKey || item.kind == SweepItemKind::RunEntry)
            continue;
        if (!FileStillRemovable(item, self_dir, user_folders, installed, self_id)) {
            result.skipped.push_back(item.display);
            continue;
        }
        if (MoveToRecycleBin(owner, item.path))
            result.removed++;
        else
            result.failed.push_back(item.display);
    }
    return result;
}

bool SweepIsRunning(const SweepApp &app, const std::vector<SweepItem> &items)
{
    std::vector<std::string> dirs;
    if (!app.install_dir.empty() && sweep_win_app_folder_is_removable(WideToUtf8(app.install_dir).c_str()) == 1)
        dirs.push_back(WideToUtf8(app.install_dir));
    for (const SweepItem &item : items)
        if (item.kind != SweepItemKind::RegistryKey && item.kind != SweepItemKind::RunEntry)
            dirs.push_back(WideToUtf8(item.path));
    if (!app.exe_path.empty())
        dirs.push_back(WideToUtf8(app.exe_path));
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    const DWORD self = GetCurrentProcessId();
    bool running = false;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok && !running; ok = Process32NextW(snapshot, &entry)) {
        if (entry.th32ProcessID == 0 || entry.th32ProcessID == self)
            continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process)
            continue;   // a process this user cannot query
        wchar_t image[MAX_PATH * 2];
        DWORD size = MAX_PATH * 2;
        if (QueryFullProcessImageNameW(process, 0, image, &size)) {
            const std::string image8 = WideToUtf8(std::wstring(image, size));
            for (const std::string &dir : dirs)
                running = running || sweep_win_path_is_under(image8.c_str(), dir.c_str()) == 1;
        }
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    return running;
}

SweepLaunch SweepResolveUninstaller(const SweepApp &app, SweepUninstallPlan &plan)
{
    plan = SweepUninstallPlan();
    if (!app.installed || app.is_protected)
        return SweepLaunch::NoCommand;
    if (app.windows_installer && sweep_win_is_guid(WideToUtf8(app.key_name).c_str()) == 1) {
        // The Windows Installer itself, from the system directory, for a validated product code.
        wchar_t system_dir[MAX_PATH];
        UINT n = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
            return SweepLaunch::Failed;
        plan.file = std::wstring(system_dir, n) + L"\\msiexec.exe";
        plan.parameters = L"/X" + app.key_name;
        if (!IsPlainFile(plan.file))
            return SweepLaunch::Failed;
    } else {
        std::string command = WideToUtf8(app.uninstall);
        if (command.empty())
            return SweepLaunch::NoCommand;
        // Every executable the command may name; the one that is an allowed, existing file is
        // started, and only when it is the only one.
        const size_t kMost = 32;
        std::vector<std::wstring> files, arguments;
        std::vector<int> usable;
        size_t start = 0, length = 0, args = 0;
        for (size_t i = 0; sweep_win_command_candidate(command.c_str(), i, &start, &length, &args) == 1; i++) {
            if (i >= kMost)
                return SweepLaunch::Refused;
            std::string exe = command.substr(start, length);
            files.push_back(Utf8ToWide(exe.c_str()));
            arguments.push_back(Utf8ToWide(command.substr(args).c_str()));
            usable.push_back(sweep_win_uninstaller_path_is_allowed(exe.c_str()) == 1 && IsPlainFile(files.back()) ? 1 : 0);
        }
        int pick = sweep_win_command_pick(usable.data(), static_cast<int>(usable.size()));
        if (pick < 0)
            return SweepLaunch::Refused;
        plan.file = files[static_cast<size_t>(pick)];
        plan.parameters = arguments[static_cast<size_t>(pick)];
    }
    plan.command_line = L"\"" + plan.file + L"\"" + (plan.parameters.empty() ? std::wstring() : L" " + plan.parameters);
    return SweepLaunch::Started;
}

SweepLaunch SweepStartUninstaller(HWND owner, const SweepApp &app, const SweepUninstallPlan &confirmed, HANDLE *process)
{
    *process = nullptr;
    // Resolved again: what is started is what the confirmation showed, or nothing.
    SweepUninstallPlan plan;
    SweepLaunch resolved = SweepResolveUninstaller(app, plan);
    if (resolved != SweepLaunch::Started)
        return resolved;
    if (plan.file != confirmed.file || plan.command_line != confirmed.command_line)
        return SweepLaunch::Failed;

    // CreateProcessW with the application path given: Windows does not search for the program,
    // append an extension or look up a file type. Nothing of the process is read; the caller
    // only waits for it.
    std::wstring folder = ParentDir(plan.file);
    std::vector<wchar_t> command_line(plan.command_line.begin(), plan.command_line.end());
    command_line.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION started = {};
    if (CreateProcessW(plan.file.c_str(), command_line.data(), nullptr, nullptr, FALSE, 0, nullptr,
                       folder.empty() ? nullptr : folder.c_str(), &startup, &started)) {
        CloseHandle(started.hThread);
        *process = started.hProcess;
        return SweepLaunch::Started;
    }
    if (GetLastError() != ERROR_ELEVATION_REQUIRED)
        return SweepLaunch::Failed;
    // The uninstaller needs an administrator: only the shell can show the Windows consent
    // prompt. It gets the full path of the file verified above, so it resolves nothing either.
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = owner;
    info.lpVerb = L"runas";
    info.lpFile = plan.file.c_str();
    info.lpParameters = plan.parameters.empty() ? nullptr : plan.parameters.c_str();
    info.lpDirectory = folder.empty() ? nullptr : folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info))
        return GetLastError() == ERROR_CANCELLED ? SweepLaunch::Cancelled : SweepLaunch::Failed;
    *process = info.hProcess;
    return SweepLaunch::Started;
}

bool SweepIsRegistered(const SweepApp &app)
{
    size_t slash = app.id.find(L'\\');
    if (slash == std::wstring::npos || app.key_name.empty())
        return false;
    const std::wstring tag = app.id.substr(0, slash);
    HKEY root = tag == L"HKCU" ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    REGSAM view = tag == L"HKLM64" ? KEY_WOW64_64KEY : (tag == L"HKLM32" ? KEY_WOW64_32KEY : 0);
    HKEY key = nullptr;
    LSTATUS rc = RegOpenKeyExW(root, (std::wstring(kUninstallKey) + L"\\" + app.key_name).c_str(), 0,
                               KEY_QUERY_VALUE | view, &key);
    if (rc == ERROR_SUCCESS)
        RegCloseKey(key);
    return rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND;   // unreadable still means "there"
}

HICON SweepLoadIcon(const std::wstring &path, int index)
{
    // Fixed local drives only: a UNC path or a mapped drive named by the registry would make
    // this PC connect to another one (and wait for it).
    if (sweep_win_path_is_drive_path(WideToUtf8(path).c_str()) != 1)
        return nullptr;
    const wchar_t root[] = { path[0], L':', L'\\', L'\0' };
    if (GetDriveTypeW(root) != DRIVE_FIXED)
        return nullptr;
    HICON small_icon = nullptr;
    if (ExtractIconExW(path.c_str(), index, nullptr, &small_icon, 1) == 0)
        return nullptr;
    return small_icon;
}

void SweepReveal(const std::wstring &path)
{
    PIDLIST_ABSOLUTE item = ILCreateFromPathW(path.c_str());
    if (!item)
        return;
    SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    ILFree(item);
}

} // namespace tmt
