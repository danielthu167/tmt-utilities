// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <functional>
#include <utility>
#include <string>

namespace tmt {

enum class BreakAction { Now, Snooze, Skip };

// The two nudge windows of a due break: a banner in the top-right corner (BREAK_TIER_BANNER)
// and a dimmed overlay with the same three buttons (BREAK_TIER_OVERLAY). Neither takes focus,
// so a click acts at once. Use from the UI thread.
class BreakNudge {
public:
    enum class Kind { Banner, Overlay };

    BreakNudge() = default;
    ~BreakNudge() { Close(); }
    BreakNudge(const BreakNudge &) = delete;
    BreakNudge &operator=(const BreakNudge &) = delete;

    // Called for Break Now / Snooze / Skip; the nudge is left open, the callback decides.
    // The callback may call Close().
    void SetOnAction(std::function<void(BreakAction)> cb) { on_action_ = std::move(cb); }
    // Shows (or replaces) the nudge; `worked` is the localized duration ("45 min") that fills
    // the %ls of IDS_BREAK_BANNER_MESSAGE / IDS_BREAK_OVERLAY_MESSAGE.
    bool Show(Kind kind, const std::wstring &worked);
    void Close();
    bool IsOpen() const { return hwnd_ != nullptr; }
    Kind kind() const { return kind_; }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

private:
    LRESULT Handle(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    void Paint(HWND hwnd);
    int HitTest(POINT pt) const;

    HWND hwnd_ = nullptr;
    Kind kind_ = Kind::Banner;
    std::wstring message_;
    POINT origin_ = {0, 0};   // top-left of the content in client coordinates
    int dpi_ = 96;
    int hot_ = -1;
    bool tracking_ = false;
    std::function<void(BreakAction)> on_action_;
};

} // namespace tmt
