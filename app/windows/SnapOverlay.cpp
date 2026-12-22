// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SnapOverlay.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "snap_dib_windows.h"
#include "snap_windows.h"
}

#include <cmath>
#include <cstring>
#include <cwchar>

namespace tmt {
namespace {
constexpr wchar_t kClass[] = L"TMTSnapOverlay";
// BGRA with an opaque alpha byte (the window is not layered; the byte is unused).
constexpr uint32_t kWhite = 0xFFFFFFFFu;
constexpr uint32_t kHoverEdge = 0xFF0A84FFu;   // blue outline of the window / display under the pointer
constexpr uint32_t kCross = 0xFFFF3333u;       // magnifier crosshair
constexpr uint32_t kHintBack = 0xFF202020u;
constexpr uint32_t kDimKeep = 166;             // of 256: the picture outside the highlight keeps 65 %
constexpr uint32_t kBoxKeep = 77;              // of 256: readout boxes keep 30 % (70 % black)
constexpr int kHintPad = 8;
constexpr int kHintMargin = 16;
// Sizes in points (96 per inch), scaled by the monitor under the pointer. Same as the macOS overlay.
constexpr double kLoupeSide = 120;
constexpr double kLoupeSpan = 40;
constexpr double kBoxGap = 16;
constexpr double kStackSpacing = 4;

uint32_t Scaled(uint32_t pixel, uint32_t keep)
{
    return 0xFF000000u | ((((pixel & 0x00FF00FFu) * keep) >> 8) & 0x00FF00FFu) |
           ((((pixel & 0x0000FF00u) * keep) >> 8) & 0x0000FF00u);
}

uint32_t Blend(uint32_t under, uint32_t over, uint32_t alpha256)
{
    uint32_t rb = ((under & 0x00FF00FFu) * (256 - alpha256) + (over & 0x00FF00FFu) * alpha256) >> 8;
    uint32_t g = ((under & 0x0000FF00u) * (256 - alpha256) + (over & 0x0000FF00u) * alpha256) >> 8;
    return 0xFF000000u | (rb & 0x00FF00FFu) | (g & 0x0000FF00u);
}

RECT ToRect(SnapRect r, int origin_x, int origin_y)
{
    if (r.w <= 0 || r.h <= 0)
        return RECT{};
    return { static_cast<LONG>(r.x) - origin_x, static_cast<LONG>(r.y) - origin_y,
             static_cast<LONG>(r.x + r.w) - origin_x, static_cast<LONG>(r.y + r.h) - origin_y };
}

RECT Grown(const RECT &r, LONG by)
{
    if (IsRectEmpty(&r))
        return r;
    return { r.left - by, r.top - by, r.right + by, r.bottom + by };
}

void Add(RECT *sum, const RECT &r)
{
    if (!IsRectEmpty(&r))
        UnionRect(sum, sum, &r);
}
}

bool SnapOverlay::Show(Mode mode, DoneFn done)
{
    Close();
    mode_ = mode;
    done_ = std::move(done);
    dragging_ = false;

    void *dpi = snap_windows_dpi_enter();
    monitors_.resize(16);
    monitors_.resize(snap_windows_monitors(monitors_.data(), monitors_.size()));
    scales_.clear();
    for (const SnapMonitorInfo &m : monitors_)
        scales_.push_back(snap_windows_monitor_scale(m.id));
    windows_.resize(256);
    windows_.resize(snap_list_windows(windows_.data(), windows_.size(), nullptr, 0, nullptr, 0));
    // Freeze before anything of ours is on screen.
    SnapRect frame = {};
    frozen_ = snap_windows_grab_virtual_screen(&frame);
    if (!frozen_) {
        snap_windows_dpi_leave(dpi);
        done_ = nullptr;
        return false;
    }
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
        wc.lpszClassName = kClass;   // no background brush: every pixel comes from the surface
        registered = RegisterClassW(&wc) != 0;
    }
    origin_x_ = static_cast<int>(frame.x);
    origin_y_ = static_cast<int>(frame.y);
    int width = static_cast<int>(frame.w), height = static_cast<int>(frame.h);
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP, origin_x_, origin_y_, width,
                              height, nullptr, nullptr, instance, this);
    if (window_ && !CreateSurface(width, height)) {
        HWND window = window_;
        window_ = nullptr;
        DestroyWindow(window);
    }
    if (!window_) {
        snap_windows_dpi_leave(dpi);
        Close();
        return false;
    }
    POINT p;
    GetCursorPos(&p);
    cursor_ = { static_cast<double>(p.x), static_cast<double>(p.y) };

    int m = snap_overlay_monitor_at(monitors_.data(), monitors_.size(), cursor_);
    UINT font_dpi = static_cast<UINT>(std::lround(96.0 * (m >= 0 ? scales_[static_cast<size_t>(m)] : 1.0)));
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, font_dpi))
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);
    if (font_)
        SelectObject(surface_dc_, font_);   // DestroySurface puts the stock font back
    SetBkMode(surface_dc_, TRANSPARENT);
    SetTextColor(surface_dc_, RGB(255, 255, 255));

    shown_ = ToRect(Highlight(), origin_x_, origin_y_);
    shown_selecting_ = false;
    PaintBase(RECT{ 0, 0, width_, height_ });
    DrawHint();
    DrawStack();
    snap_windows_dpi_leave(dpi);
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(window_);
    return true;
}

void SnapOverlay::Close()
{
    HWND window = window_;
    window_ = nullptr;
    if (window)
        DestroyWindow(window);
    DestroySurface();
    snap_image_release(frozen_);
    frozen_ = nullptr;
}

bool SnapOverlay::CreateSurface(int width, int height)
{
    DestroySurface();
    if (width <= 0 || height <= 0)
        return false;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    HDC screen = GetDC(nullptr);
    void *bits = nullptr;
    surface_dc_ = CreateCompatibleDC(screen);
    surface_ = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!surface_dc_ || !surface_ || !bits) {
        DestroySurface();
        return false;
    }
    surface_old_ = SelectObject(surface_dc_, surface_);
    pixels_ = static_cast<uint32_t *>(bits);
    width_ = width;
    height_ = height;
    shown_ = RECT{};
    stack_ = RECT{};
    return true;
}

void SnapOverlay::DestroySurface()
{
    if (surface_dc_ && font_)
        SelectObject(surface_dc_, GetStockObject(SYSTEM_FONT));
    if (surface_dc_ && surface_old_)
        SelectObject(surface_dc_, surface_old_);
    if (surface_)
        DeleteObject(surface_);
    if (surface_dc_)
        DeleteDC(surface_dc_);
    if (font_)
        DeleteObject(font_);
    surface_dc_ = nullptr;
    surface_ = nullptr;
    surface_old_ = nullptr;
    font_ = nullptr;
    pixels_ = nullptr;
    width_ = height_ = 0;
    hint_pixels_.clear();
    hint_ = RECT{};
}

// r, limited to clip and the surface, in one colour.
void SnapOverlay::Fill(const RECT &r, const RECT &clip, uint32_t pixel)
{
    RECT c;
    RECT bounds = { 0, 0, width_, height_ };
    if (!pixels_ || !IntersectRect(&c, &r, &clip) || !IntersectRect(&c, &c, &bounds))
        return;
    for (LONG y = c.top; y < c.bottom; y++) {
        uint32_t *row = pixels_ + static_cast<size_t>(y) * static_cast<size_t>(width_);
        for (LONG x = c.left; x < c.right; x++)
            row[x] = pixel;
    }
}

// Darkens what is drawn in r (the backing of a readout box).
void SnapOverlay::Shade(const RECT &r, uint32_t keep)
{
    RECT c;
    RECT bounds = { 0, 0, width_, height_ };
    if (!pixels_ || !IntersectRect(&c, &r, &bounds))
        return;
    for (LONG y = c.top; y < c.bottom; y++) {
        uint32_t *row = pixels_ + static_cast<size_t>(y) * static_cast<size_t>(width_);
        for (LONG x = c.left; x < c.right; x++)
            row[x] = Scaled(row[x], keep);
    }
}

// The picture itself inside clip: frozen pixels inside the highlight, dimmed ones outside, the
// highlight's outline and the hint. The readouts are drawn over it by DrawStack.
void SnapOverlay::PaintBase(const RECT &clip)
{
    RECT c;
    RECT bounds = { 0, 0, width_, height_ };
    if (!pixels_ || !frozen_ || !IntersectRect(&c, &clip, &bounds))
        return;
    RECT lit;
    bool has_lit = IntersectRect(&lit, &shown_, &c) != 0;
    const uint32_t *source = reinterpret_cast<const uint32_t *>(frozen_->bgra);
    for (LONG y = c.top; y < c.bottom; y++) {
        size_t offset = static_cast<size_t>(y) * static_cast<size_t>(width_);
        const uint32_t *src = source + offset;
        uint32_t *row = pixels_ + offset;
        bool lit_row = has_lit && y >= lit.top && y < lit.bottom;
        LONG dim_end = lit_row ? lit.left : c.right;
        for (LONG x = c.left; x < dim_end; x++)
            row[x] = Scaled(src[x], kDimKeep);
        if (lit_row) {
            std::memcpy(row + lit.left, src + lit.left, static_cast<size_t>(lit.right - lit.left) * sizeof(uint32_t));
            for (LONG x = lit.right; x < c.right; x++)
                row[x] = Scaled(src[x], kDimKeep);
        }
    }
    if (!IsRectEmpty(&shown_)) {
        const RECT &s = shown_;
        if (shown_selecting_) {
            // One white pixel around the selection, outside it: nothing of the selection is covered.
            Fill(RECT{ s.left - 1, s.top - 1, s.right + 1, s.top }, c, kWhite);
            Fill(RECT{ s.left - 1, s.bottom, s.right + 1, s.bottom + 1 }, c, kWhite);
            Fill(RECT{ s.left - 1, s.top, s.left, s.bottom }, c, kWhite);
            Fill(RECT{ s.right, s.top, s.right + 1, s.bottom }, c, kWhite);
        } else {
            Fill(RECT{ s.left, s.top, s.right, s.top + 2 }, c, kHoverEdge);
            Fill(RECT{ s.left, s.bottom - 2, s.right, s.bottom }, c, kHoverEdge);
            Fill(RECT{ s.left, s.top, s.left + 2, s.bottom }, c, kHoverEdge);
            Fill(RECT{ s.right - 2, s.top, s.right, s.bottom }, c, kHoverEdge);
        }
    }
    RECT overlap;
    if (!hint_pixels_.empty() && IntersectRect(&overlap, &c, &hint_)) {
        size_t w = static_cast<size_t>(hint_.right - hint_.left);
        for (LONG y = overlap.top; y < overlap.bottom; y++) {
            const uint32_t *src = hint_pixels_.data() + static_cast<size_t>(y - hint_.top) * w +
                                  static_cast<size_t>(overlap.left - hint_.left);
            std::memcpy(pixels_ + static_cast<size_t>(y) * static_cast<size_t>(width_) + overlap.left, src,
                        static_cast<size_t>(overlap.right - overlap.left) * sizeof(uint32_t));
        }
    }
}

// Draws the hint once on an opaque box near the top-left of the pointer's monitor and keeps its
// pixels, so the picture can be repainted under it without drawing text again.
void SnapOverlay::DrawHint()
{
    std::wstring hint = LoadStr(IDS_SNAP_OVERLAY_HINT);
    int m = snap_overlay_monitor_at(monitors_.data(), monitors_.size(), cursor_);
    int left = kHintMargin, top = kHintMargin;
    if (m >= 0) {
        left += static_cast<int>(monitors_[static_cast<size_t>(m)].frame.x) - origin_x_;
        top += static_cast<int>(monitors_[static_cast<size_t>(m)].frame.y) - origin_y_;
    }
    SIZE text = {};
    GetTextExtentPoint32W(surface_dc_, hint.c_str(), static_cast<int>(hint.size()), &text);
    RECT box = { left, top, left + text.cx + 2 * kHintPad, top + text.cy + 2 * kHintPad };
    RECT bounds = { 0, 0, width_, height_ };
    IntersectRect(&hint_, &box, &bounds);
    Fill(hint_, bounds, kHintBack);
    TextOutW(surface_dc_, left + kHintPad, top + kHintPad, hint.c_str(), static_cast<int>(hint.size()));
    GdiFlush();
    hint_pixels_.clear();
    for (LONG y = hint_.top; y < hint_.bottom; y++) {
        const uint32_t *row = pixels_ + static_cast<size_t>(y) * static_cast<size_t>(width_);
        hint_pixels_.insert(hint_pixels_.end(), row + hint_.left, row + hint_.right);
    }
}

// The magnifier: `side` pixels round, each frozen pixel around the pointer enlarged to
// loupe.cell pixels, a faint grid, and a crosshair that frames the pixel under the pointer.
void SnapOverlay::DrawLoupe(int left, int top, int side, const SnapLoupe &loupe)
{
    const uint32_t *source = reinterpret_cast<const uint32_t *>(frozen_->bgra);
    double centre = side / 2.0, cell = loupe.cell;
    double border = side >= 200 ? 3.0 : 2.0;
    double outer2 = centre * centre, inner2 = (centre - border) * (centre - border);
    int half = loupe.span / 2;
    bool grid = cell >= 3.0;
    // First pixel of each cell, so grid lines and the crosshair sit on cell edges.
    auto cell_start = [cell](int index) { return static_cast<int>(std::floor(index * cell)); };
    int c0 = cell_start(half), c1 = cell_start(half + 1) - 1, mid = (c0 + c1) / 2;
    for (int dy = 0; dy < side; dy++) {
        int y = top + dy;
        if (y < 0 || y >= height_)
            continue;
        uint32_t *row = pixels_ + static_cast<size_t>(y) * static_cast<size_t>(width_);
        int cy = static_cast<int>(dy / cell);
        int sy = loupe.py - half + cy;
        for (int dx = 0; dx < side; dx++) {
            int x = left + dx;
            double fx = dx + 0.5 - centre, fy = dy + 0.5 - centre, d2 = fx * fx + fy * fy;
            if (x < 0 || x >= width_ || d2 > outer2)
                continue;
            if (d2 > inner2) {
                row[x] = kWhite;
                continue;
            }
            int cx = static_cast<int>(dx / cell);
            int sx = loupe.px - half + cx;
            uint32_t pixel = 0xFF000000u;   // outside the screen: black
            if (sx >= 0 && sx < width_ && sy >= 0 && sy < height_)
                pixel = source[static_cast<size_t>(sy) * static_cast<size_t>(width_) + static_cast<size_t>(sx)] |
                        0xFF000000u;
            if (grid && ((cx > 0 && dx == cell_start(cx)) || (cy > 0 && dy == cell_start(cy))))
                pixel = Blend(pixel, kWhite, 38);
            bool in_x = dx >= c0 && dx <= c1, in_y = dy >= c0 && dy <= c1;
            if (in_x && in_y) {
                if (dx == c0 || dx == c1 || dy == c0 || dy == c1)
                    pixel = Blend(pixel, kCross, 230);   // frame of the pixel under the pointer
            } else if ((dx == mid && !in_y) || (dy == mid && !in_x)) {
                pixel = Blend(pixel, kCross, 230);
            }
            row[x] = pixel;
        }
    }
}

// The size readout and the magnifier as one stack next to the pointer, flipping at the edges of
// the pointer's monitor. Remembers the area it covered in stack_.
void SnapOverlay::DrawStack()
{
    stack_ = RECT{};
    int m = snap_overlay_monitor_at(monitors_.data(), monitors_.size(), cursor_);
    if (m < 0 || !pixels_ || !frozen_)
        return;
    const SnapRect monitor = monitors_[static_cast<size_t>(m)].frame;
    double scale = scales_[static_cast<size_t>(m)];

    // Pixel size of what a release would capture now: digits and the sign only, locale-neutral.
    SnapRect area = Highlight();
    wchar_t label[48] = L"";
    if (area.w >= 1 && area.h >= 1)
        std::swprintf(label, 48, L"%d \u00D7 %d", static_cast<int>(area.w), static_cast<int>(area.h));
    int label_len = static_cast<int>(std::wcslen(label));
    SIZE label_text = {}, digit = {};
    GetTextExtentPoint32W(surface_dc_, L"0", 1, &digit);
    if (label_len)
        GetTextExtentPoint32W(surface_dc_, label, label_len, &label_text);
    int pad_x = static_cast<int>(std::lround(5 * scale)), pad_y = static_cast<int>(std::lround(2 * scale));
    int label_w = label_len ? label_text.cx + 2 * pad_x : 0, label_h = label_len ? label_text.cy + 2 * pad_y : 0;

    int side = static_cast<int>(std::lround(kLoupeSide * scale));
    SnapLoupe loupe = {};
    SnapPoint local = { cursor_.x - origin_x_, cursor_.y - origin_y_ };
    bool has_loupe = snap_loupe_compute(local, 1.0, side, kLoupeSpan * scale, SnapPixelRect{ 0, 0, width_, height_ },
                                        &loupe) != 0;
    char caption[32] = "";
    if (has_loupe && snap_format_pixel_point(caption, sizeof(caption),
                                             loupe.px - (static_cast<int32_t>(monitor.x) - origin_x_),
                                             loupe.py - (static_cast<int32_t>(monitor.y) - origin_y_)) < 0)
        caption[0] = '\0';
    int caption_h = has_loupe ? digit.cy + 2 * pad_y + pad_y : 0;
    int spacing = label_len && has_loupe ? static_cast<int>(std::lround(kStackSpacing * scale)) : 0;
    int stack_w = label_w > (has_loupe ? side : 0) ? label_w : (has_loupe ? side : 0);
    int stack_h = label_h + spacing + (has_loupe ? side + caption_h : 0);
    if (stack_w <= 0 || stack_h <= 0)
        return;
    SnapRect box = snap_place_box(cursor_, stack_w, stack_h, monitor, kBoxGap * scale);
    int left = static_cast<int>(box.x) - origin_x_, top = static_cast<int>(box.y) - origin_y_;

    if (label_len) {
        Shade(RECT{ left, top, left + label_w, top + label_h }, kBoxKeep);
        TextOutW(surface_dc_, left + pad_x, top + pad_y, label, label_len);
        GdiFlush();
    }
    if (has_loupe) {
        int loupe_top = top + label_h + spacing;
        DrawLoupe(left, loupe_top, side, loupe);
        wchar_t text[32];
        int n = 0;
        for (; caption[n] && n < 31; n++)
            text[n] = static_cast<wchar_t>(caption[n]);
        if (n) {
            SIZE size = {};
            GetTextExtentPoint32W(surface_dc_, text, n, &size);
            int pill_w = size.cx + 2 * pad_x + 2, pill_left = left + (side - pill_w) / 2;
            int pill_top = loupe_top + side + pad_y;
            Shade(RECT{ pill_left, pill_top, pill_left + pill_w, pill_top + size.cy + 2 * pad_y }, kBoxKeep);
            TextOutW(surface_dc_, pill_left + pad_x + 1, pill_top + pad_y, text, n);
            GdiFlush();
        }
    }
    RECT covered = { left, top, left + stack_w, top + stack_h };
    RECT bounds = { 0, 0, width_, height_ };
    IntersectRect(&stack_, &covered, &bounds);
}

// Repaints what changed since the last call (the old and new highlight, the old and new
// readouts) and shows it. No allocation: the surface is reused on every move.
void SnapOverlay::Update(bool full)
{
    if (!window_ || !pixels_)
        return;
    RECT next = ToRect(Highlight(), origin_x_, origin_y_);
    bool selecting = Selecting();
    RECT dirty = {};
    if (full) {
        shown_ = next;
        shown_selecting_ = selecting;
        dirty = RECT{ 0, 0, width_, height_ };
        PaintBase(dirty);
    } else {
        RECT old_stack = stack_;
        if (!EqualRect(&next, &shown_) || selecting != shown_selecting_) {
            RECT before = Grown(shown_, 1), after = Grown(next, 1);
            shown_ = next;
            shown_selecting_ = selecting;
            PaintBase(before);
            PaintBase(after);
            Add(&dirty, before);
            Add(&dirty, after);
        }
        PaintBase(old_stack);
        Add(&dirty, old_stack);
    }
    DrawStack();
    Add(&dirty, stack_);
    RECT bounds = { 0, 0, width_, height_ };
    if (!IntersectRect(&dirty, &dirty, &bounds))
        return;
    InvalidateRect(window_, &dirty, FALSE);
    UpdateWindow(window_);
}

SnapPoint SnapOverlay::Point(LPARAM lparam) const
{
    return { static_cast<double>(origin_x_ + static_cast<short>(LOWORD(lparam))),
             static_cast<double>(origin_y_ + static_cast<short>(HIWORD(lparam))) };
}

bool SnapOverlay::Square() const
{
    return (GetKeyState(VK_SHIFT) & 0x8000) != 0;
}

// The same rule as the final pick: a press that has not left the click radius is a click.
bool SnapOverlay::Selecting() const
{
    return dragging_ && mode_ == Mode::Area && !snap_is_click(down_, cursor_, SNAP_CLICK_THRESHOLD);
}

SnapRect SnapOverlay::Highlight() const
{
    if (Selecting()) {
        // A drag is clipped to the monitor it started on, snapped as snap_overlay_resolve does.
        SnapRect r = snap_rect_from_drag(down_, cursor_, Square() ? 1 : 0);
        int m = snap_overlay_monitor_at(monitors_.data(), monitors_.size(), down_);
        SnapRect source = {};
        SnapPixelRect pixels = {};
        if (m < 0 || !snap_capture_rect_for(r, monitors_[static_cast<size_t>(m)].frame, 1.0, &source, &pixels))
            return SnapRect{ 0, 0, 0, 0 };
        return source;
    }
    return snap_overlay_hover(windows_.data(), windows_.size(), monitors_.data(), monitors_.size(), cursor_,
                              nullptr);
}

void SnapOverlay::Finish(bool picked)
{
    SnapPick pick = {};
    SnapImage *image = nullptr;
    if (picked) {
        SnapPoint down = mode_ == Mode::Window ? cursor_ : down_;
        pick = snap_overlay_resolve(windows_.data(), windows_.size(), monitors_.data(), monitors_.size(), down,
                                    cursor_, Square() ? 1 : 0);
        if (pick.kind != SNAP_PICK_NONE && frozen_) {
            SnapPixelRect cut = { static_cast<int32_t>(pick.source.x) - origin_x_,
                                  static_cast<int32_t>(pick.source.y) - origin_y_,
                                  static_cast<int32_t>(pick.source.w), static_cast<int32_t>(pick.source.h) };
            image = snap_image_crop(frozen_, cut);
        }
    }
    DoneFn done = std::move(done_);
    Close();
    if (done)
        done(pick, image);
    else
        snap_image_release(image);
}

LRESULT CALLBACK SnapOverlay::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto *self = reinterpret_cast<SnapOverlay *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<SnapOverlay *>(reinterpret_cast<CREATESTRUCTW *>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self && self->window_ == window)
        return self->OnMessage(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT SnapOverlay::OnMessage(UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(window_, &ps);
        if (surface_dc_)
            BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
                   ps.rcPaint.bottom - ps.rcPaint.top, surface_dc_, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        EndPaint(window_, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        cursor_ = Point(lparam);
        Update(false);
        return 0;
    case WM_LBUTTONDOWN:
        down_ = cursor_ = Point(lparam);
        dragging_ = true;
        SetCapture(window_);
        Update(false);
        return 0;
    case WM_LBUTTONUP:
        if (!dragging_)
            return 0;   // an up without our own down (button held when the shortcut fired)
        cursor_ = Point(lparam);
        ReleaseCapture();
        Finish(true);
        return 0;
    case WM_RBUTTONDOWN:
        Finish(false);
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE)
            Finish(false);
        else if (wparam == VK_SHIFT)
            Update(false);   // square on / off without moving the pointer
        return 0;
    case WM_KEYUP:
        if (wparam == VK_SHIFT)
            Update(false);
        return 0;
    case WM_DISPLAYCHANGE:
        Finish(false);   // the frozen picture no longer matches the screens
        return 0;
    case WM_ERASEBKGND:
        return 1;
    default:
        break;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}

}
