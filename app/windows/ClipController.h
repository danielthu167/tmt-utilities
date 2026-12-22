// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include "ClipPicker.h"
#include "ModuleController.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "clip_platform.h"
#include "clip_store.h"
}

namespace tmt {

// Records Unicode text, file lists and images from the clipboard into clip-core's history and
// lets the user paste one back from the picker. The global shortcut (Ctrl+Alt+V unless another
// one is chosen in the tray menu) and the clipboard listener live on a message-only window of
// this controller because ModuleController has no window-message hook.
class ClipController final : public ModuleController, private ClipPickerDelegate {
public:
    ~ClipController() override { Shutdown(); }
    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    bool OnTrayClick() override;
    void OnResume() override;

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static void CALLBACK OnForeground(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child,
                                      DWORD thread, DWORD time);
    static bool IsPasteTarget(HWND window);
    static void OnRemoved(const ClipItem *item, void *ctx);
    // ClipPickerDelegate
    std::vector<ClipPickerRow> ClipRows() override;
    void ClipPick(uint64_t id, bool paste) override;
    bool ClipDelete(uint64_t id) override;
    void ClipSetPinned(uint64_t id, bool pinned) override;
    std::wstring ClipSetNote(uint64_t id, const std::wstring &note) override;
    HBITMAP ClipThumbnail(uint64_t id, int max_width, int max_height, SIZE *size) override;

    void Record();
    void OpenPicker();
    void ClearHistory();
    void RegisterShortcut();
    std::wstring ShortcutProblem() const;
    void Expire();
    void LoadNotes();
    void LoadSettings();
    void SaveSettings() const;
    long ReadBlob(const ClipItem &item, unsigned char *buf, size_t cap);

    ModuleHost *host_ = nullptr;
    HWND owner_ = nullptr;     // host window: owner for dialogs and the picker
    HWND window_ = nullptr;    // message-only window
    bool hotkey_ = false;      // the chosen shortcut is registered
    bool listening_ = false;
    bool paused_ = false;
    bool com_ready_ = false;
    unsigned shortcut_ = 0;    // index into the shortcut choices
    HWND paste_target_ = nullptr;
    HWND last_foreground_ = nullptr;   // last foreground window that can take a paste
    HWINEVENTHOOK foreground_hook_ = nullptr;
    ClipPicker picker_;
    ClipPlatformFiles files_ = {};
    std::unique_ptr<ClipHistory> history_;
    std::unique_ptr<ClipStore> store_;
    std::vector<char> buffer_;   // CLIP_MAX_ITEM_BYTES + 1, reused for every clipboard read
    std::unordered_map<uint64_t, std::string> notes_;   // item id -> UTF-8 note
};

}
