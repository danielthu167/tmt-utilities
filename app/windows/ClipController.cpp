// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ClipController.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "clip_files_windows.h"
#include "clip_hash.h"
#include "clip_image_windows.h"
#include "clip_kind.h"
#include "clip_search.h"
#include "clip_text.h"
#include "clip_watcher_windows.h"
}

#include <objbase.h>

#include <cstdio>
#include <ctime>
#include <cstring>
#include <cwchar>

namespace tmt {
namespace {
constexpr int kHotkeyId = 1;
constexpr UINT_PTR kPasteTimer = 1;
constexpr UINT_PTR kExpiryTimer = 2;
constexpr UINT kExpiryIntervalMs = 3600u * 1000u;   // hourly, plus after resume
constexpr size_t kMaxRows = 500;
constexpr size_t kPreviewBytes = 4096;   // enough for a card and the search text
constexpr wchar_t kClass[] = L"TMTClipMsgWindow";

// Shortcut choices, all on V like the macOS app. The first one is the default.
struct Shortcut {
    UINT modifiers;
    UINT label;
};
constexpr Shortcut kShortcuts[] = {
    { MOD_CONTROL | MOD_ALT, IDS_CLIP_SHORTCUT_CTRL_ALT_V },
    { MOD_CONTROL | MOD_SHIFT, IDS_CLIP_SHORTCUT_CTRL_SHIFT_V },
    { MOD_ALT | MOD_SHIFT, IDS_CLIP_SHORTCUT_ALT_SHIFT_V },
    { MOD_WIN | MOD_ALT, IDS_CLIP_SHORTCUT_WIN_ALT_V },
};
constexpr unsigned kShortcutCount = sizeof(kShortcuts) / sizeof(kShortcuts[0]);
static_assert(IDM_CLIP_SHORTCUT_LAST - IDM_CLIP_SHORTCUT_FIRST + 1 == kShortcutCount,
              "one menu command per shortcut choice");

// The controller the foreground WinEvent hook reports to (the hook has no context pointer;
// a Clip app runs one controller).
ClipController *g_foreground_owner = nullptr;

const std::wstring &Subkey()
{
    static const std::wstring key = RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0);
    return key;
}

uint32_t CountChars(const char *s, size_t len)
{
    uint32_t n = 0;
    for (size_t i = 0; i < len; i++)
        n += (static_cast<unsigned char>(s[i]) & 0xc0u) != 0x80u;
    return n;
}

void SendCtrlV()
{
    INPUT in[4] = {};
    for (INPUT &i : in)
        i.type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_CONTROL;
    in[1].ki.wVk = 'V';
    in[2].ki.wVk = 'V';
    in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3].ki.wVk = VK_CONTROL;
    in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, in, sizeof(INPUT));
}

// Drops a code point cut in half by reading only the first bytes of a blob.
size_t TrimPartialUtf8(const unsigned char *text, size_t len)
{
    while (len > 0 && (text[len - 1] & 0xc0u) == 0x80u)
        len--;
    if (len > 0 && text[len - 1] >= 0xc0u)
        len--;
    return len;
}

// Card text: file lists show names without their folders; everything loses its '\r'.
std::string PreviewText(ClipKind kind, const char *text, size_t len)
{
    std::string out;
    out.reserve(len);
    size_t line_start = 0;
    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        if (c == '\r')
            continue;
        if (c == '\n') {
            line_start = out.size() + 1;
        } else if (kind == CLIP_KIND_FILE && (c == '\\' || c == '/')) {
            out.erase(line_start);   // keep only what follows the last separator
            continue;
        }
        out.push_back(c);
    }
    return out;
}

// "notepad.exe" -> "notepad".
std::wstring SourceName(const char *source)
{
    std::wstring name = Utf8ToWide(source);
    if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0)
        name.resize(name.size() - 4);
    return name;
}
}

bool ClipController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    owner_ = window;
    LoadSettings();
    // The image codecs are COM objects. A thread that is already in another apartment still works.
    com_ready_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));

    char dir[1024];
    history_ = std::make_unique<ClipHistory>();
    store_ = std::make_unique<ClipStore>();
    buffer_.assign(CLIP_MAX_ITEM_BYTES + 1, '\0');
    if (clip_platform_windows_default_dir(dir, sizeof(dir)) != 0 || clip_platform_files_init(&files_, dir) != 0) {
        MessageBoxW(owner_, LoadStr(IDS_CLIP_ERR_STORE).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        return false;
    }
    clip_store_init(store_.get(), &files_.ops);
    int64_t now = static_cast<int64_t>(time(nullptr));
    // Backup or antivirus software may hold the index for a moment. Never go on with an empty
    // history then: the next save would replace the real one.
    ClipLoadResult loaded = clip_store_load(store_.get(), history_.get(), now);
    for (int tries = 0; loaded == CLIP_LOAD_ERROR && tries < 10; tries++) {
        Sleep(100);
        loaded = clip_store_load(store_.get(), history_.get(), now);
    }
    if (loaded == CLIP_LOAD_ERROR) {
        MessageBoxW(owner_, LoadStr(IDS_CLIP_ERR_STORE).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        return false;
    }
    clip_history_merge_duplicates(history_.get(), OnRemoved, this);
    clip_history_expire(history_.get(), now, CLIP_MAX_AGE_SEC, OnRemoved, this);
    clip_store_save(store_.get(), history_.get());
    clip_store_remove_orphans(store_.get(), history_.get(), now - CLIP_MAX_AGE_SEC);
    LoadNotes();

    // Opened from the tray, the foreground window is the taskbar: remember the last app window
    // instead so the paste goes there.
    g_foreground_owner = this;
    if (IsPasteTarget(GetForegroundWindow()))
        last_foreground_ = GetForegroundWindow();
    foreground_hook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnForeground, 0,
                                       0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);
    window_ = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
    if (!window_)
        return false;
    listening_ = clip_watch_start(window_) == 0;
    // A shortcut another program owns is reported in the tooltip and the menu, never in a
    // dialog: the app keeps working from the tray.
    RegisterShortcut();
    SetTimer(window_, kExpiryTimer, kExpiryIntervalMs, nullptr);
    return true;
}

void ClipController::Shutdown()
{
    picker_.Close();
    if (foreground_hook_)
        UnhookWinEvent(foreground_hook_);
    foreground_hook_ = nullptr;
    if (g_foreground_owner == this)
        g_foreground_owner = nullptr;
    if (window_) {
        if (hotkey_)
            UnregisterHotKey(window_, kHotkeyId);
        if (listening_)
            clip_watch_stop(window_);
        KillTimer(window_, kPasteTimer);
        KillTimer(window_, kExpiryTimer);
        DestroyWindow(window_);
    }
    window_ = nullptr;
    hotkey_ = listening_ = false;
    host_ = nullptr;
    if (com_ready_)
        CoUninitialize();
    com_ready_ = false;
}

void ClipController::RegisterShortcut()
{
    if (!window_)
        return;
    if (hotkey_)
        UnregisterHotKey(window_, kHotkeyId);
    hotkey_ = RegisterHotKey(window_, kHotkeyId, kShortcuts[shortcut_].modifiers | MOD_NOREPEAT, 'V') != 0;
    if (host_)
        host_->TooltipChanged();
}

// Empty while the shortcut works; otherwise the line that names the shortcut another program owns.
std::wstring ClipController::ShortcutProblem() const
{
    if (hotkey_ || !window_)
        return std::wstring();
    wchar_t text[128];
    if (std::swprintf(text, 128, LoadStr(IDS_CLIP_ERR_HOTKEY).c_str(), LoadStr(kShortcuts[shortcut_].label).c_str()) < 0)
        return std::wstring();
    return text;
}

bool ClipController::Tooltip(wchar_t *out, size_t capacity)
{
    if (capacity == 0)
        return false;
    std::wstring text = ShortcutProblem();
    if (text.empty())
        text = LoadStr(paused_ ? IDS_CLIP_TOOLTIP_PAUSED : IDS_CLIP_TOOLTIP_ON);
    wcsncpy_s(out, capacity, text.c_str(), _TRUNCATE);
    return true;
}

std::vector<MenuEntry> ClipController::MenuEntries()
{
    std::vector<MenuEntry> entries;
    entries.push_back(MenuEntry::MakeItem(IDM_CLIP_OPEN, LoadStr(IDS_CLIP_MENU_OPEN)));
    std::wstring problem = ShortcutProblem();
    if (!problem.empty())
        entries.push_back(MenuEntry::MakeItem(0, problem, false, true));
    entries.push_back(MenuEntry::MakeItem(IDM_CLIP_PAUSE, LoadStr(IDS_CLIP_MENU_PAUSE), paused_));
    std::vector<MenuEntry> choices;
    for (unsigned i = 0; i < kShortcutCount; i++) {
        // A shortcut that could not be registered shows no check mark.
        choices.push_back(MenuEntry::MakeItem(IDM_CLIP_SHORTCUT_FIRST + i, LoadStr(kShortcuts[i].label),
                                              hotkey_ && i == shortcut_));
    }
    entries.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_CLIP_MENU_SHORTCUT), std::move(choices)));
    entries.push_back(MenuEntry::MakeItem(IDM_CLIP_CLEAR, LoadStr(IDS_CLIP_MENU_CLEAR)));
    return entries;
}

void ClipController::OnCommand(UINT id)
{
    if (id == IDM_CLIP_OPEN) {
        OpenPicker();
    } else if (id == IDM_CLIP_CLEAR) {
        ClearHistory();
    } else if (id == IDM_CLIP_PAUSE) {
        paused_ = !paused_;
        SaveSettings();
        if (host_)
            host_->TooltipChanged();
    } else if (id >= IDM_CLIP_SHORTCUT_FIRST && id <= IDM_CLIP_SHORTCUT_LAST) {
        shortcut_ = id - IDM_CLIP_SHORTCUT_FIRST;
        SaveSettings();
        RegisterShortcut();
    }
}

bool ClipController::OnTrayClick()
{
    OpenPicker();
    return true;
}

LRESULT CALLBACK ClipController::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<ClipController *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<ClipController *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else if (self && message == WM_CLIPBOARDUPDATE) {
        self->Record();
        return 0;
    } else if (self && message == WM_HOTKEY && wparam == kHotkeyId) {
        self->OpenPicker();
        return 0;
    } else if (self && message == WM_TIMER && wparam == kPasteTimer) {
        KillTimer(window, kPasteTimer);
        // The target may be closed or have refused the focus: the item then stays on the clipboard.
        if (HWND front = GetForegroundWindow();
            front && self->paste_target_ && IsWindow(self->paste_target_) &&
            GetAncestor(front, GA_ROOTOWNER) == GetAncestor(self->paste_target_, GA_ROOTOWNER))
            SendCtrlV();
        return 0;
    } else if (self && message == WM_TIMER && wparam == kExpiryTimer) {
        self->Expire();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void ClipController::OnResume()
{
    // The hourly timer may not have fired during a long sleep.
    if (history_ && store_)
        Expire();
}

// A window the user could paste into: a top-level window of another process that is not the
// taskbar, its overflow area or the desktop.
bool ClipController::IsPasteTarget(HWND window)
{
    if (!window || !IsWindow(window))
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId())
        return false;
    wchar_t cls[64] = {};
    GetClassNameW(window, cls, 64);
    static const wchar_t *const kShell[] = {
        L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland", L"Progman", L"WorkerW",
    };
    for (const wchar_t *name : kShell)
        if (!wcscmp(cls, name))
            return false;
    return true;
}

void CALLBACK ClipController::OnForeground(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD)
{
    if (g_foreground_owner && object == OBJID_WINDOW && IsPasteTarget(window))
        g_foreground_owner->last_foreground_ = window;
}

void ClipController::Expire()
{
    int64_t now = static_cast<int64_t>(time(nullptr));
    size_t removed = clip_history_expire(history_.get(), now, CLIP_MAX_AGE_SEC, OnRemoved, this);
    removed += clip_history_enforce_size(history_.get(), CLIP_MAX_TOTAL_BYTES, OnRemoved, this);
    if (removed) {
        clip_store_save(store_.get(), history_.get());
        picker_.Reload();   // no-op while the picker is closed
    }
}

void ClipController::OnRemoved(const ClipItem *item, void *ctx)
{
    auto *self = static_cast<ClipController *>(ctx);
    clip_store_remove_blob(self->store_.get(), item);
    self->notes_.erase(item->id);
}

void ClipController::Record()
{
    ClipWatchRead read;
    if (paused_ || !clip_watch_read(&read, buffer_.data(), buffer_.size()))
        return;

    ClipItem item = {};
    if (read.kind == CLIP_WATCH_FILES) {
        item.kind = CLIP_KIND_FILE;
        item.char_count = read.count;   // payload is paths, one per line
    } else if (read.kind == CLIP_WATCH_IMAGE) {
        item.kind = CLIP_KIND_IMAGE;    // payload is a PNG
        item.width = read.width;
        item.height = read.height;
    } else {
        item.kind = clip_kind_link_ok(buffer_.data(), read.len) ? CLIP_KIND_LINK : CLIP_KIND_TEXT;
        item.char_count = CountChars(buffer_.data(), read.len);
        item.height = clip_text_line_count(buffer_.data(), read.len);
    }
    item.created_unix = static_cast<int64_t>(time(nullptr));
    std::snprintf(item.source_app, sizeof(item.source_app), "%s", read.source);
    item.hash = clip_hash_bytes(buffer_.data(), read.len);
    item.byte_size = read.len;

    ClipAddResult added = clip_history_add(history_.get(), &item, OnRemoved, this);
    if (added == CLIP_ADD_FULL)
        return;
    if (added == CLIP_ADD_INSERTED &&
        clip_store_write_blob(store_.get(), &item, buffer_.data(), read.len) != 0) {
        clip_history_remove(history_.get(), item.id, OnRemoved, this);
        return;
    }
    clip_history_enforce_size(history_.get(), CLIP_MAX_TOTAL_BYTES, OnRemoved, this);
    clip_store_save(store_.get(), history_.get());
    picker_.Reload();   // no-op while the picker is closed
}

long ClipController::ReadBlob(const ClipItem &item, unsigned char *buf, size_t cap)
{
    char name[64];
    clip_blob_name(&item, name, sizeof(name));
    return files_.ops.read_file(files_.ops.ctx, name, buf, cap);
}

void ClipController::LoadNotes()
{
    unsigned char note[CLIP_NOTE_MAX_BYTES];
    notes_.clear();
    for (size_t i = 0; i < history_->count; i++) {
        const ClipItem &item = history_->items[i];
        char name[64];
        clip_note_blob_name(&item, name, sizeof(name));
        if (!files_.ops.file_exists(files_.ops.ctx, name))
            continue;
        long n = files_.ops.read_file(files_.ops.ctx, name, note, sizeof(note) - 1);
        if (n > 0)
            notes_[item.id].assign(reinterpret_cast<const char *>(note), static_cast<size_t>(n));
    }
}

void ClipController::OpenPicker()
{
    if (picker_.IsOpen()) {
        picker_.Close();
        return;
    }
    HWND front = GetForegroundWindow();
    paste_target_ = IsPasteTarget(front) ? front : last_foreground_;
    picker_.Show(owner_, this);
}

std::vector<ClipPickerRow> ClipController::ClipRows()
{
    std::vector<ClipPickerRow> rows;
    unsigned char preview[kPreviewBytes + 1];
    std::vector<char> folded;
    for (size_t i = 0; i < history_->count && rows.size() < kMaxRows; i++) {
        const ClipItem &item = history_->items[i];
        if (item.kind == CLIP_KIND_PASSWORD || (item.flags & CLIP_ITEM_ENCRYPTED))
            continue;   // nothing on Windows writes these; never list a payload that cannot be read
        ClipPickerRow row;
        row.id = item.id;
        row.kind = item.kind;
        row.pinned = (item.flags & CLIP_ITEM_PINNED) != 0;
        row.created = item.created_unix;
        row.bytes = item.byte_size;
        row.source = SourceName(item.source_app);
        auto note = notes_.find(item.id);
        std::string note_utf8 = note != notes_.end() ? note->second : std::string();
        row.note = Utf8ToWide(note_utf8.c_str());

        std::string haystack;
        if (item.kind == CLIP_KIND_IMAGE) {
            row.width = item.width;
            row.height = item.height;
        } else {
            long n = ReadBlob(item, preview, kPreviewBytes);
            if (n <= 0)
                continue;
            size_t len = static_cast<size_t>(n);
            if (len == kPreviewBytes)
                len = TrimPartialUtf8(preview, len);
            preview[len] = '\0';
            const char *text = reinterpret_cast<const char *>(preview);
            row.chars = item.char_count;
            row.lines = item.kind == CLIP_KIND_FILE ? 0 : item.height;
            row.code = item.kind == CLIP_KIND_TEXT && clip_text_looks_like_code(text, len) != 0;
            row.text = Utf8ToWide(PreviewText(item.kind, text, len).c_str());
            haystack.assign(text, len);
        }
        // Search also finds an item by its note and by the program it came from.
        haystack += '\n';
        haystack += note_utf8;
        haystack += '\n';
        haystack += item.source_app;
        folded.resize(haystack.size() * 2 + 1);
        size_t folded_len = clip_search_fold(haystack.c_str(), haystack.size(), folded.data(), folded.size());
        row.folded.assign(folded.data(), folded_len);
        rows.push_back(std::move(row));
    }
    return rows;
}

void ClipController::ClipPick(uint64_t id, bool paste)
{
    const ClipItem *found = clip_history_find(history_.get(), id);
    if (!found)
        return;
    ClipItem item = *found;
    long n = ReadBlob(item, reinterpret_cast<unsigned char *>(buffer_.data()), buffer_.size() - 1);
    if (n <= 0)
        return;
    size_t len = static_cast<size_t>(n);
    int rc = item.kind == CLIP_KIND_FILE    ? clip_watch_write_files(window_, buffer_.data(), len)
             : item.kind == CLIP_KIND_IMAGE ? clip_watch_write_image(window_, buffer_.data(), len)
                                            : clip_watch_write_text(window_, buffer_.data(), len);
    if (rc != 0)
        return;
    clip_history_touch(history_.get(), id, static_cast<int64_t>(time(nullptr)));
    clip_store_save(store_.get(), history_.get());
    if (!paste)
        return;   // Ctrl+C in the picker: on the clipboard only
    if (paste_target_ && IsWindow(paste_target_))
        SetForegroundWindow(paste_target_);
    SetTimer(window_, kPasteTimer, 120, nullptr);   // let focus settle before Ctrl+V; it checks the target
}

bool ClipController::ClipDelete(uint64_t id)
{
    if (!clip_history_remove(history_.get(), id, OnRemoved, this))
        return false;   // pinned, or already gone
    clip_store_save(store_.get(), history_.get());
    return true;
}

void ClipController::ClipSetPinned(uint64_t id, bool pinned)
{
    if (clip_history_set_pinned(history_.get(), id, pinned ? 1 : 0))
        clip_store_save(store_.get(), history_.get());
}

std::wstring ClipController::ClipSetNote(uint64_t id, const std::wstring &note)
{
    const ClipItem *item = clip_history_find(history_.get(), id);
    if (!item)
        return std::wstring();
    std::string typed = WideToUtf8(note);
    char clean[CLIP_NOTE_MAX_BYTES];
    size_t len = clip_note_normalize(typed.c_str(), typed.size(), clean, sizeof(clean));
    if (clip_store_write_note(store_.get(), item, clean, len) != 0)
        return std::wstring();
    if (len == 0) {
        notes_.erase(id);
        return std::wstring();
    }
    notes_[id].assign(clean, len);
    return Utf8ToWide(clean);
}

HBITMAP ClipController::ClipThumbnail(uint64_t id, int max_width, int max_height, SIZE *size)
{
    const ClipItem *item = clip_history_find(history_.get(), id);
    if (!item || item->kind != CLIP_KIND_IMAGE || max_width <= 0 || max_height <= 0)
        return nullptr;
    long n = ReadBlob(*item, reinterpret_cast<unsigned char *>(buffer_.data()), buffer_.size() - 1);
    if (n <= 0)
        return nullptr;
    unsigned char *pixels = nullptr;
    uint32_t width = 0, height = 0;
    if (clip_image_png_to_bgra(buffer_.data(), static_cast<size_t>(n), static_cast<uint32_t>(max_width),
                               static_cast<uint32_t>(max_height), 1, &pixels, &width, &height) != 0)
        return nullptr;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(width);
    info.bmiHeader.biHeight = -static_cast<LONG>(height);   // top row first, as decoded
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap && bits) {
        std::memcpy(bits, pixels, static_cast<size_t>(width) * height * 4u);
        size->cx = static_cast<LONG>(width);
        size->cy = static_cast<LONG>(height);
    }
    clip_image_free(pixels);
    return bitmap;
}

void ClipController::ClearHistory()
{
    if (MessageBoxW(owner_, LoadStr(IDS_CLIP_CLEAR_MESSAGE).c_str(), LoadStr(IDS_CLIP_CLEAR_TITLE).c_str(),
                    MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDOK)
        return;
    clip_history_clear(history_.get(), OnRemoved, this);
    clip_store_save(store_.get(), history_.get());
    clip_store_remove_orphans(store_.get(), history_.get(), INT64_MAX);
    picker_.Reload();
}

void ClipController::LoadSettings()
{
    HKEY key;
    paused_ = false;
    shortcut_ = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, L"PauseRecording", nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) ==
            ERROR_SUCCESS && type == REG_DWORD)
        paused_ = value != 0;
    value = 0;
    size = sizeof(value);
    if (RegQueryValueExW(key, L"Shortcut", nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) ==
            ERROR_SUCCESS && type == REG_DWORD && value < kShortcutCount)
        shortcut_ = value;
    RegCloseKey(key);
}

void ClipController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, Subkey().c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    DWORD value = paused_ ? 1 : 0;
    RegSetValueExW(key, L"PauseRecording", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    value = shortcut_;
    RegSetValueExW(key, L"Shortcut", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    RegCloseKey(key);
}

}
