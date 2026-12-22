// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include "ModuleController.h"
#include "SnapOverlay.h"

#include <string>

struct SnapImage;

namespace tmt {

// Capture area / screen / window to a PNG in the save folder and on the clipboard, and the
// receipt link. The shortcut pair (snap_shortcut.h; default Ctrl+Alt+S area, Ctrl+Alt+F screen)
// lives on a message-only window of this controller because ModuleController has no
// window-message hook; a second instance started by a link posts to the same window.
class SnapController final : public ModuleController {
public:
    ~SnapController() override { Shutdown(); }
    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static void OnCaptured(SnapImage *image, int status, const char *detail, void *ctx);
    void RegisterHotkeys();
    void UnregisterHotkeys();
    std::wstring ShortcutLabel(bool screen) const;
    void Capture(UINT id);
    void StartOverlay(SnapOverlay::Mode mode);
    void OnPick(const SnapPick &pick, SnapImage *image);
    void CaptureScreen();
    SnapImage *CropToPick(SnapImage *image) const;
    void Save(SnapImage *image, double scale);
    void Fail(unsigned int message_id);
    void HandleReceiptUrl();

    ModuleHost *host_ = nullptr;
    HWND owner_ = nullptr;
    HWND window_ = nullptr;   // message-only window
    bool enabled_ = true;
    int pair_ = 0;            // index into the shortcut pairs
    bool hotkeys_ = false;    // both shortcuts of the pair are registered
    bool warning_open_ = false;
    SnapOverlay overlay_;
    UINT menu_command_ = 0;   // capture chosen from the menu, run once the menu has left the screen
    SnapPick pending_ = {};
    SnapImage *fallback_ = nullptr;   // the frozen cut for pending_, used when the window capture fails
    double scale_ = 1.0;              // pixels per point of the capture in flight
    bool window_attempt_ = false;     // the capture in flight is snap_capture_window for pending_
    double last_receipt_url_ = -1;    // seconds (monotonic) of the last receipt link run, < 0: none
    bool receipt_alert_open_ = false;
};

}
