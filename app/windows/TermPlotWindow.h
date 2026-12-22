// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

extern "C" {
#include "term_lines.h"
#include "term_plot.h"
}

namespace tmt {

// The live plot of one serial window: every received line that holds numbers adds one sample
// per series (core plot parser and ring). Owned by the serial window, so it closes with it.
class TermPlotWindow {
public:
    TermPlotWindow() = default;
    ~TermPlotWindow() { Close(); }
    TermPlotWindow(const TermPlotWindow &) = delete;
    TermPlotWindow &operator=(const TermPlotWindow &) = delete;

    bool Open(HWND owner, const std::wstring &title);
    void Close();
    bool IsOpen() const { return hwnd_ != nullptr; }
    // Received bytes, as they came from the port.
    void Feed(const unsigned char *data, size_t n);
    // Repaints when samples arrived since the last call.
    void Refresh();

private:
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    static void OnLine(void *ctx, const unsigned char *line, size_t len, int truncated);
    void Paint(HDC dc, const RECT &rc);

    HWND hwnd_ = nullptr;
    bool dirty_ = false;
    TermLines lines_ = {};
    TermPlotRing ring_ = {};
};

} // namespace tmt
