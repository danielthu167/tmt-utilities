// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <functional>

namespace tmt {

// A thin red rectangle just outside the recorded area: click-through, always on top and kept
// out of screen captures (and outside the recorded rectangle anyway), so it never shows in
// the video.
class RecFrame {
public:
    RecFrame() = default;
    RecFrame(const RecFrame &) = delete;
    RecFrame &operator=(const RecFrame &) = delete;
    ~RecFrame() { Hide(); }

    // Shows the frame around `target` (virtual-screen pixels), or moves it there.
    void Show(const RECT &target);
    void Hide();

private:
    HWND window_ = nullptr;
    RECT shown_ = {};
};

// The 3-2-1 number in the middle of the screen that is about to be recorded. Esc cancels.
class RecCountdown {
public:
    using CancelFn = std::function<void()>;
    RecCountdown() = default;
    RecCountdown(const RecCountdown &) = delete;
    RecCountdown &operator=(const RecCountdown &) = delete;
    ~RecCountdown() { Close(); }

    // `screen` is the monitor rectangle to centre on. `cancel` runs when the user presses Esc;
    // it must not close this window from inside the call (post a message instead).
    bool Show(const RECT &screen, unsigned number, CancelFn cancel);
    void SetNumber(unsigned number);
    void Close();
    bool IsOpen() const { return window_ != nullptr; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void Paint();
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    unsigned number_ = 0;
    CancelFn cancel_;
};

} // namespace tmt
