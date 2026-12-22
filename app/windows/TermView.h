// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>

extern "C" {
#include "vt_screen.h"
}

namespace tmt {

// A GDI cell grid over a VtScreen: draws dirty rows, maps keys / IME text to VT bytes,
// scrollback with the wheel, mouse selection, copy and bracketed paste. The scrolled-back
// view and the selection are kept on absolute lines, so output never moves them.
class TermView {
public:
    using SendFn = std::function<void(const std::string &)>;
    using GridFn = std::function<void(int rows, int cols)>;
    // Ctrl+Shift+<vk> the view does not use itself; returns true when the window handled it.
    using ShortcutFn = std::function<bool(WPARAM vk)>;

    bool Create(HWND parent, VtScreen *screen, SendFn send, GridFn grid, ShortcutFn shortcut);
    HWND Handle() const { return hwnd_; }
    void Resize(int width, int height);
    // Recreates the font for a new DPI and refits the grid to the current size.
    void SetDpi(int dpi);
    // Invalidates the rows the screen reports as dirty (everything once lines scrolled).
    void Refresh();
    // Back to the live view with no selection, after the screen was cleared.
    void Reset();

private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT OnMessage(UINT msg, WPARAM wp, LPARAM lp);
    void Paint(HDC dc, const RECT &clip);
    bool OnKey(WPARAM vk);
    void OnChar(wchar_t c);
    void Send(const std::wstring &text, bool alt);
    void Select(int x, int y, bool start);
    void Copy();
    void Paste();
    void Cell(int x, int y, int *row, int *col) const;
    bool Ordered(int64_t *r0, int *c0, int64_t *r1, int *c1) const;
    int64_t TopLine() const { return static_cast<int64_t>(total_) - offset_; }
    void Layout(int width, int height);

    HWND hwnd_ = nullptr;
    VtScreen *screen_ = nullptr;
    SendFn send_;
    GridFn grid_;
    ShortcutFn shortcut_;
    HFONT font_ = nullptr, bold_ = nullptr;
    int cw_ = 8, ch_ = 16;
    int offset_ = 0;                  // rows scrolled back
    uint64_t total_ = 0;              // vt_screen_scrolled_total at the last refresh
    bool selecting_ = false, has_sel_ = false, eat_char_ = false;
    // Selection anchor and end: absolute line (scrolled total + screen row) and column.
    int64_t ar_ = 0, br_ = 0;
    int ac_ = 0, bc_ = 0;
    wchar_t high_ = 0;                // pending high surrogate
};

} // namespace tmt
