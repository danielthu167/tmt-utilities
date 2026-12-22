// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermView.h"

#include <windowsx.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "Strings.h"

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtTermView";
const COLORREF kAnsi[16] = {
    RGB(12, 12, 12),    RGB(205, 49, 49),   RGB(13, 188, 121),  RGB(229, 229, 16),
    RGB(36, 114, 200),  RGB(188, 63, 188),  RGB(17, 168, 205),  RGB(229, 229, 229),
    RGB(102, 102, 102), RGB(241, 76, 76),   RGB(35, 209, 139),  RGB(245, 245, 67),
    RGB(59, 142, 234),  RGB(214, 112, 214), RGB(41, 184, 219),  RGB(255, 255, 255)};
const COLORREF kDefaultFg = RGB(204, 204, 204);
const COLORREF kDefaultBg = RGB(12, 12, 12);

COLORREF Color(uint32_t c, bool fg)
{
    if (c == 0)
        return fg ? kDefaultFg : kDefaultBg;
    if (c & 0x02000000)
        return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
    unsigned idx = c & 255;
    if (idx < 16)
        return kAnsi[idx];
    if (idx < 232) {
        static const int lv[6] = {0, 95, 135, 175, 215, 255};
        idx -= 16;
        return RGB(lv[idx / 36], lv[(idx / 6) % 6], lv[idx % 6]);
    }
    int g = 8 + 10 * static_cast<int>(idx - 232);
    return RGB(g, g, g);
}

// UTF-16 for one code point; returns the unit count.
int ToUtf16(uint32_t cp, wchar_t *out)
{
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) {
        out[0] = L' ';
        return 1;
    }
    if (cp < 0x10000) {
        out[0] = static_cast<wchar_t>(cp);
        return 1;
    }
    cp -= 0x10000;
    out[0] = static_cast<wchar_t>(0xD800 + (cp >> 10));
    out[1] = static_cast<wchar_t>(0xDC00 + (cp & 0x3FF));
    return 2;
}

// xterm keys. num == 0: a final letter, sent as CSI <final> (SS3 <final> when ss3, or for the
// cursor keys in application mode); num > 0: CSI <num> ~. With modifiers both become
// CSI 1;<mod> <final> / CSI <num>;<mod> ~, mod = 1 + Shift + 2*Alt + 4*Ctrl.
struct KeySeq { WPARAM vk; int num; char final; bool cursor, ss3; };
const KeySeq kKeys[] = {
    {VK_UP, 0, 'A', true, false},    {VK_DOWN, 0, 'B', true, false},  {VK_RIGHT, 0, 'C', true, false},
    {VK_LEFT, 0, 'D', true, false},  {VK_HOME, 0, 'H', true, false},  {VK_END, 0, 'F', true, false},
    {VK_INSERT, 2, '~', false, false}, {VK_DELETE, 3, '~', false, false},
    {VK_PRIOR, 5, '~', false, false},  {VK_NEXT, 6, '~', false, false},
    {VK_F1, 0, 'P', false, true},    {VK_F2, 0, 'Q', false, true},    {VK_F3, 0, 'R', false, true},
    {VK_F4, 0, 'S', false, true},    {VK_F5, 15, '~', false, false},  {VK_F6, 17, '~', false, false},
    {VK_F7, 18, '~', false, false},  {VK_F8, 19, '~', false, false},  {VK_F9, 20, '~', false, false},
    {VK_F10, 21, '~', false, false}, {VK_F11, 23, '~', false, false}, {VK_F12, 24, '~', false, false}};

bool Down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

int PointSize(int dpi) { return -MulDiv(10, dpi, 72); }

} // namespace

bool TermView::Create(HWND parent, VtScreen *screen, SendFn send, GridFn grid, ShortcutFn shortcut)
{
    screen_ = screen;
    send_ = std::move(send);
    grid_ = std::move(grid);
    shortcut_ = std::move(shortcut);
    total_ = vt_screen_scrolled_total(screen_);
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
        wc.lpszClassName = kClass;
        if (!RegisterClassW(&wc))
            return false;
        registered = true;
    }
    SetDpi(static_cast<int>(GetDpiForWindow(parent)));
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, parent, nullptr,
                            GetModuleHandleW(nullptr), this);
    return hwnd_ != nullptr && font_ != nullptr;
}

void TermView::SetDpi(int dpi)
{
    dpi = dpi > 0 ? dpi : USER_DEFAULT_SCREEN_DPI;
    HFONT font = CreateFontW(PointSize(dpi), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HFONT bold = CreateFontW(PointSize(dpi), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    if (!font || !bold) {
        if (font)
            DeleteObject(font);
        if (bold)
            DeleteObject(bold);
        return;
    }
    if (font_)
        DeleteObject(font_);
    if (bold_)
        DeleteObject(bold_);
    font_ = font;
    bold_ = bold;
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, font_);
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    cw_ = std::max<int>(1, tm.tmAveCharWidth);
    ch_ = std::max<int>(1, tm.tmHeight);
    if (hwnd_) {
        RECT rc;
        GetClientRect(hwnd_, &rc);
        Layout(rc.right, rc.bottom);
    }
}

void TermView::Resize(int width, int height)
{
    MoveWindow(hwnd_, 0, 0, width, height, TRUE);
}

void TermView::Layout(int width, int height)
{
    if (grid_ && width > 0 && height > 0)
        grid_(std::max(1, height / ch_), std::max(1, width / cw_));
    total_ = vt_screen_scrolled_total(screen_);   // a shrink may push rows into history
    offset_ = 0;
    has_sel_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TermView::Reset()
{
    total_ = vt_screen_scrolled_total(screen_);
    offset_ = 0;
    has_sel_ = selecting_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TermView::Refresh()
{
    static uint8_t dirty[VT_SCREEN_MAX_DIM];
    int rows = vt_screen_rows(screen_);
    int count = vt_screen_take_dirty(screen_, dirty);
    uint64_t total = vt_screen_scrolled_total(screen_);
    uint64_t moved = total - total_;
    total_ = total;
    if (moved > 0) {
        // Every visible row shifted: keep a scrolled-back view on the same lines (as far as
        // the history reaches) and repaint it all. The selection lives on absolute lines.
        if (offset_ > 0)
            offset_ = static_cast<int>(std::min<uint64_t>(static_cast<uint64_t>(offset_) + moved,
                                                          static_cast<uint64_t>(vt_screen_scrollback_count(screen_))));
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (count == 0)
        return;
    if (offset_ > 0) {
        // Clamp after the history shrank (ED 3); dirty rows sit offset_ rows lower on screen.
        offset_ = std::min(offset_, vt_screen_scrollback_count(screen_));
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    for (int r = 0; r < rows; r++) {
        if (!dirty[r])
            continue;
        RECT rc = {0, r * ch_, 32767, (r + 1) * ch_};
        InvalidateRect(hwnd_, &rc, FALSE);
    }
}

LRESULT CALLBACK TermView::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TermView *self;
    if (msg == WM_NCCREATE) {
        self = static_cast<TermView *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TermView *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    return self ? self->OnMessage(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT TermView::OnMessage(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        Paint(dc, ps.rcPaint);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SIZE:
        Layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_SETFOCUS:
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS;
    case WM_KEYDOWN:
        OnKey(wp);
        return 0;
    case WM_SYSKEYDOWN:
        // Alt+<key> and F10 come here; Alt+F4 and every key without a sequence stay with the
        // system (close, Alt+Space menu, Alt+letter as WM_SYSCHAR).
        if (!(wp == VK_F4 && Down(VK_MENU)) && OnKey(wp))
            return 0;
        break;
    case WM_CHAR:
        OnChar(static_cast<wchar_t>(wp));
        return 0;
    case WM_SYSCHAR:
        if (wp == 0x08) {   // Alt+Backspace: ESC DEL
            Send(std::wstring(1, L'\x7f'), true);
            return 0;
        }
        if (wp > L' ') {
            Send(std::wstring(1, static_cast<wchar_t>(wp)), true);
            return 0;
        }
        break;
    case WM_MOUSEWHEEL: {
        int lines = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 3;
        int next = std::clamp(offset_ + lines, 0, vt_screen_scrollback_count(screen_));
        if (next != offset_) {
            offset_ = next;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetFocus(hwnd_);
        SetCapture(hwnd_);
        Select(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), true);
        return 0;
    case WM_MOUSEMOVE:
        if (selecting_)
            Select(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false);
        return 0;
    case WM_LBUTTONUP:
        selecting_ = false;
        ReleaseCapture();
        return 0;
    case WM_RBUTTONUP:
        // With a selection: copy it and drop it (like the console); never paste then.
        if (has_sel_) {
            Copy();
            has_sel_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            Paste();
        }
        return 0;
    case WM_DESTROY:
        DeleteObject(font_);
        DeleteObject(bold_);
        font_ = bold_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

void TermView::Cell(int x, int y, int *row, int *col) const
{
    *row = std::clamp(y / ch_, 0, vt_screen_rows(screen_) - 1);
    *col = std::clamp(x / cw_, 0, vt_screen_cols(screen_) - 1);
}

void TermView::Select(int x, int y, bool start)
{
    int r, c;
    Cell(x, y, &r, &c);
    int64_t line = TopLine() + r;
    if (start) {
        selecting_ = true;
        ar_ = br_ = line;
        ac_ = bc_ = c;
    } else {
        br_ = line;
        bc_ = c;
    }
    has_sel_ = !(ar_ == br_ && ac_ == bc_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool TermView::Ordered(int64_t *r0, int *c0, int64_t *r1, int *c1) const
{
    bool swap = br_ < ar_ || (br_ == ar_ && bc_ < ac_);
    *r0 = swap ? br_ : ar_;
    *c0 = swap ? bc_ : ac_;
    *r1 = swap ? ar_ : br_;
    *c1 = swap ? ac_ : bc_;
    return has_sel_;
}

void TermView::Paint(HDC dc, const RECT &clip)
{
    int rows = vt_screen_rows(screen_), cols = vt_screen_cols(screen_);
    int cur_r = 0, cur_c = 0, cur_vis = 0, sc0 = 0, sc1 = 0;
    int64_t sr0 = 0, sr1 = 0, top = TopLine();
    vt_screen_cursor(screen_, &cur_r, &cur_c, &cur_vis);
    bool sel = Ordered(&sr0, &sc0, &sr1, &sc1);
    HBRUSH bg = CreateSolidBrush(kDefaultBg);
    RECT right = {cols * cw_, clip.top, clip.right, clip.bottom};
    RECT below = {clip.left, rows * ch_, clip.right, clip.bottom};
    FillRect(dc, &right, bg);
    FillRect(dc, &below, bg);
    DeleteObject(bg);
    SetBkMode(dc, OPAQUE);
    for (int r = clip.top / ch_; r <= std::min(rows - 1, static_cast<int>(clip.bottom / ch_)); r++) {
        const VtCell *row = vt_screen_row(screen_, r - offset_);
        int y = r * ch_;
        for (int c = 0; c < cols;) {
            VtCell cell = row ? row[c] : VtCell{};
            int span = (cell.attr & VT_ATTR_WIDE) && c + 1 < cols ? 2 : 1;
            uint32_t fg = cell.fg, bgc = cell.bg;
            COLORREF f = Color(fg, true), b = Color(bgc, false);
            if (cell.attr & VT_ATTR_INVERSE)
                std::swap(f, b);
            SetTextColor(dc, f);
            SetBkColor(dc, b);
            SelectObject(dc, (cell.attr & VT_ATTR_BOLD) ? bold_ : font_);
            wchar_t text[2];
            int n = (cell.attr & VT_ATTR_WIDE_TAIL) ? 0 : ToUtf16(cell.cp, text);
            RECT rc = {c * cw_, y, (c + span) * cw_, y + ch_};
            if (n == 0) {
                text[0] = L' ';
                n = 1;
            }
            ExtTextOutW(dc, rc.left, y, ETO_OPAQUE, &rc, text, n, nullptr);
            if (cell.attr & VT_ATTR_UNDERLINE)
                PatBlt(dc, rc.left, y + ch_ - 1, rc.right - rc.left, 1, DSTINVERT);
            c += span;
        }
        int64_t line = top + r;
        if (sel && line >= sr0 && line <= sr1) {
            int from = line == sr0 ? std::min(sc0, cols - 1) : 0;
            int to = line == sr1 ? std::min(sc1, cols - 1) : cols - 1;
            PatBlt(dc, from * cw_, y, (to - from + 1) * cw_, ch_, DSTINVERT);
        }
        if (cur_vis && offset_ == 0 && r == cur_r)
            PatBlt(dc, cur_c * cw_, y, cw_, ch_, DSTINVERT);
    }
}

void TermView::Send(const std::wstring &text, bool alt)
{
    offset_ = 0;
    std::string bytes = WideToUtf8(text);
    send_(alt ? "\x1b" + bytes : bytes);
}

bool TermView::OnKey(WPARAM vk)
{
    bool ctrl = Down(VK_CONTROL), shift = Down(VK_SHIFT), alt = Down(VK_MENU);
    eat_char_ = false;
    if (ctrl && shift && !alt && vk >= 'A' && vk <= 'Z') {
        // Copy, paste and the window's shortcuts: their control byte must not be sent too.
        if (vk == 'C')
            Copy();
        else if (vk == 'V')
            Paste();
        else if (!shortcut_ || !shortcut_(vk))
            return false;
        eat_char_ = true;
        return true;
    }
    for (const KeySeq &k : kKeys) {
        if (k.vk != vk)
            continue;
        int mod = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
        char seq[16];
        if (mod > 1 && k.num == 0)
            snprintf(seq, sizeof seq, "\x1b[1;%d%c", mod, k.final);
        else if (mod > 1)
            snprintf(seq, sizeof seq, "\x1b[%d;%d~", k.num, mod);
        else if (k.num > 0)
            snprintf(seq, sizeof seq, "\x1b[%d~", k.num);
        else
            snprintf(seq, sizeof seq, "\x1b%c%c",
                     k.ss3 || (k.cursor && vt_screen_mode(screen_, VT_MODE_APP_CURSOR)) ? 'O' : '[', k.final);
        offset_ = 0;
        send_(seq);
        return true;
    }
    return false;
}

void TermView::OnChar(wchar_t c)
{
    if (eat_char_) {
        eat_char_ = false;
        return;
    }
    // Backspace sends DEL like xterm and macOS; Ctrl+Backspace (DEL from Windows) sends BS.
    if (Down(VK_BACK) && (c == 0x08 || c == 0x7f))
        c = c == 0x08 ? 0x7f : 0x08;
    if (c >= 0xD800 && c < 0xDC00) {
        high_ = c;
        return;
    }
    std::wstring text(1, c);
    if (c >= 0xDC00 && c < 0xE000) {
        if (!high_)
            return;
        text.insert(text.begin(), high_);
    }
    high_ = 0;
    Send(text, false);
}

void TermView::Copy()
{
    int64_t r0, r1;
    int c0, c1;
    if (!Ordered(&r0, &c0, &r1, &c1))
        return;
    std::wstring out;
    int cols = vt_screen_cols(screen_);
    int64_t oldest = -static_cast<int64_t>(vt_screen_scrollback_count(screen_));
    for (int64_t r = r0; r <= r1; r++) {
        int64_t idx = r - static_cast<int64_t>(total_);   // screen row; < 0 is history
        const VtCell *row = idx >= oldest && idx < vt_screen_rows(screen_)
                                ? vt_screen_row(screen_, static_cast<int>(idx))
                                : nullptr;
        std::wstring line;
        for (int c = (r == r0 ? c0 : 0); row && c <= (r == r1 ? std::min(c1, cols - 1) : cols - 1); c++) {
            if (row[c].attr & VT_ATTR_WIDE_TAIL)
                continue;
            wchar_t u[2];
            line.append(u, ToUtf16(row[c].cp, u));
        }
        while (!line.empty() && line.back() == L' ')
            line.pop_back();
        out += line;
        if (r < r1)
            out += L"\r\n";
    }
    if (!OpenClipboard(hwnd_))
        return;
    EmptyClipboard();
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (out.size() + 1) * sizeof(wchar_t));
    if (mem) {
        std::memcpy(GlobalLock(mem), out.c_str(), (out.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(mem);
        SetClipboardData(CF_UNICODETEXT, mem);
    }
    CloseClipboard();
}

void TermView::Paste()
{
    if (!OpenClipboard(hwnd_))
        return;
    std::wstring text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(h))) {
            text = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    std::wstring lines;
    lines.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == L'\n' && i > 0 && text[i - 1] == L'\r')
            continue;
        lines += text[i] == L'\n' ? L'\r' : text[i];
    }
    std::string bytes = WideToUtf8(lines);
    // Never let pasted text end bracketed paste early. Step back after a removal: the pieces
    // around it may form the sequence again.
    const std::string end = "\x1b[201~";
    for (size_t at = 0; (at = bytes.find(end, at)) != std::string::npos; at = at > end.size() ? at - end.size() : 0)
        bytes.erase(at, end.size());
    if (bytes.empty())
        return;
    offset_ = 0;
    if (vt_screen_mode(screen_, VT_MODE_BRACKETED_PASTE))
        bytes = "\x1b[200~" + bytes + "\x1b[201~";
    send_(bytes);
}

} // namespace tmt
