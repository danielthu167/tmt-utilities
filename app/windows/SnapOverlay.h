// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <cstdint>
#include <functional>
#include <vector>

extern "C" {
#include "snap_loupe.h"
#include "snap_overlay_logic.h"
#include "snap_platform.h"
}

namespace tmt {

// The area picker on a frozen screen: Show() takes one picture of the whole virtual screen and
// one topmost window displays it, dimmed outside the highlight. Drag picks an area (Shift: a
// square), a click picks the window (or the monitor) under the pointer, Esc or a right click
// cancels. A size readout and a magnifier with the pointer's pixel position follow the pointer.
// All geometry is snap_overlay_logic and the result is cut from the same picture the user saw,
// so what is highlighted is exactly what is captured.
class SnapOverlay {
public:
    enum class Mode { Area, Window };
    // kind NONE = cancelled. `image` is the frozen screen cut to pick.source, owned by the
    // callee (snap_image_release); nullptr when cancelled or out of memory.
    using DoneFn = std::function<void(const SnapPick &pick, SnapImage *image)>;
    ~SnapOverlay() { Close(); }
    bool Show(Mode mode, DoneFn done);
    bool IsOpen() const { return window_ != nullptr; }
    HWND Handle() const { return window_; }
    void Close();

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT OnMessage(UINT message, WPARAM wparam, LPARAM lparam);
    SnapPoint Point(LPARAM lparam) const;
    bool Selecting() const;
    SnapRect Highlight() const;
    bool Square() const;
    void Finish(bool picked);
    bool CreateSurface(int width, int height);
    void DestroySurface();
    void Fill(const RECT &r, const RECT &clip, uint32_t pixel);
    void Shade(const RECT &r, uint32_t keep);
    void PaintBase(const RECT &clip);
    void DrawHint();
    void DrawStack();
    void DrawLoupe(int left, int top, int side, const SnapLoupe &loupe);
    void Update(bool full);
    HWND window_ = nullptr;
    SnapImage *frozen_ = nullptr;  // the virtual screen when Show() ran
    HDC surface_dc_ = nullptr;     // memory DC holding surface_
    HBITMAP surface_ = nullptr;    // what the window shows: BGRA, top-down, virtual-screen size
    HGDIOBJ surface_old_ = nullptr;
    HFONT font_ = nullptr;
    uint32_t *pixels_ = nullptr;
    int width_ = 0, height_ = 0;
    RECT shown_ = {};              // highlight currently drawn (client pixels), empty = none
    bool shown_selecting_ = false; // shown_ is a dragged selection (white ring), not a hover
    RECT stack_ = {};              // size readout + magnifier currently drawn
    RECT hint_ = {};               // hint box (client pixels)
    std::vector<uint32_t> hint_pixels_;   // the hint box, redrawn over the picture
    Mode mode_ = Mode::Area;
    DoneFn done_;
    std::vector<SnapWindowInfo> windows_;
    std::vector<SnapMonitorInfo> monitors_;
    std::vector<double> scales_;        // pixels per point of each monitor
    int origin_x_ = 0, origin_y_ = 0;   // virtual-screen origin
    bool dragging_ = false;
    SnapPoint down_ = {}, cursor_ = {};
};

}
