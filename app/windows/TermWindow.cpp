// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermWindow.h"

#include <commctrl.h>
#include <shobjidl.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#include "Strings.h"
#include "resource.h"

extern "C" {
#include "term_hex.h"
}

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtTermWindow";
const UINT_PTR kTimer = 1;
const int kMacros = 4;
const int kSendStrip = 34;                // height of the serial send box row, 96-DPI pixels
const size_t kPtyWriteBudget = 4096;     // bytes per tick: the UI never waits long on a full pipe
std::vector<TermWindow *> g_windows;

void ShowError(const std::wstring &text, const std::wstring &title, HWND owner = nullptr)
{
    MessageBoxW(owner, text.c_str(), title.c_str(), MB_OK | MB_ICONERROR);
}

// About two ticks of line time (10 bits per byte), so a serial write returns quickly.
size_t SerialWriteBudget(unsigned long baud)
{
    return std::clamp<size_t>(static_cast<size_t>(baud / 312), 16, 4096);
}

// Asks for the log file with the shell save dialog; empty when cancelled.
std::wstring PickLogPath(HWND owner)
{
    std::wstring path;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileSaveDialog *dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(FileSaveDialog), nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dlg)))) {
        std::wstring logs = LoadStr(IDS_TERM_LOG_FILTER), all = LoadStr(IDS_TERM_LOG_ALL);
        COMDLG_FILTERSPEC types[] = {{logs.c_str(), L"*.log"}, {all.c_str(), L"*.*"}};
        dlg->SetFileTypes(2, types);
        dlg->SetDefaultExtension(L"log");
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t name[64];
        swprintf(name, 64, L"term-%04u%02u%02u-%02u%02u%02u.log", t.wYear, t.wMonth, t.wDay, t.wHour,
                 t.wMinute, t.wSecond);
        dlg->SetFileName(name);
        IShellItem *item = nullptr;
        if (SUCCEEDED(dlg->Show(owner)) && SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                path = p;
                CoTaskMemFree(p);
            }
            item->Release();
        }
        dlg->Release();
    }
    if (SUCCEEDED(init))
        CoUninitialize();
    return path;
}

} // namespace

bool TermWindow::OpenShell(const std::wstring &shell_exe)
{
    TermWindow *w = new TermWindow();
    if (w->Init(LoadStr(IDS_TERM_TITLE_SHELL)) && w->StartShell(shell_exe))
        return true;
    if (w->hwnd_)
        DestroyWindow(w->hwnd_);
    else
        delete w;
    return false;
}

bool TermWindow::OpenSerial(const TermPortInfo &port, const TermSerialOptions &options)
{
    TermWindow *w = new TermWindow();
    w->options_ = options;
    w->is_serial_ = true;
    if (w->Init(LoadStrWithArg(IDS_TERM_TITLE_SERIAL, port.name)) && w->StartSerial(port))
        return true;
    if (w->hwnd_)
        DestroyWindow(w->hwnd_);
    else
        delete w;
    return false;
}

bool TermWindow::OpenSsh(const TermHost &host, const TermHost *jump)
{
    TermWindow *w = new TermWindow();
    w->is_ssh_ = true;
    wchar_t title[256];
    std::swprintf(title, 256, LoadStr(IDS_TERM_TITLE_SSH).c_str(), TermHostStore::DisplayName(host).c_str());
    if (w->Init(title) && w->StartSsh(host, jump))
        return true;
    if (w->hwnd_)
        DestroyWindow(w->hwnd_);
    else
        delete w;
    return false;
}

void TermWindow::CloseAll()
{
    std::vector<TermWindow *> open = g_windows;
    for (TermWindow *w : open)
        DestroyWindow(w->hwnd_);
}

bool TermWindow::Init(const std::wstring &title)
{
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_TMT_APP));
        wc.lpszClassName = kClass;
        if (!RegisterClassW(&wc))
            return false;
        registered = true;
    }
    screen_ = vt_screen_create(30, 100, 5000);
    if (!screen_)
        return false;
    creating_ = true;   // a failed create destroys the window; the caller then owns the object
    hwnd_ = CreateWindowExW(0, kClass, title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 900,
                            580, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    creating_ = false;
    if (!hwnd_)
        return false;
    // The default size is in 96-DPI pixels: scale it for the monitor the window opened on.
    int dpi = static_cast<int>(GetDpiForWindow(hwnd_));
    if (dpi > USER_DEFAULT_SCREEN_DPI)
        SetWindowPos(hwnd_, nullptr, 0, 0, MulDiv(900, dpi, USER_DEFAULT_SCREEN_DPI),
                     MulDiv(580, dpi, USER_DEFAULT_SCREEN_DPI), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (is_serial_) {
        AddSerialMenu();
        AddSerialUi();
    }
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    RECT rc;
    GetClientRect(hwnd_, &rc);
    Layout(rc.right, rc.bottom);   // fixes the grid before the session starts
    SetFocus(view_.Handle());
    return true;
}

// Serial actions sit in the window menu (title bar icon / Alt+Space), with Ctrl+Shift shortcuts.
void TermWindow::AddSerialMenu()
{
    HMENU menu = GetSystemMenu(hwnd_, FALSE);
    if (!menu)
        return;
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TERM_CLEAR, LoadStr(IDS_TERM_MENU_CLEAR).c_str());
    AppendMenuW(menu, MF_STRING, IDM_TERM_LOG, LoadStr(IDS_TERM_MENU_LOG).c_str());
}

bool TermWindow::StartShell(const std::wstring &shell_exe)
{
    std::string path = WideToUtf8(shell_exe);
    char *argv[] = {const_cast<char *>(path.c_str()), nullptr};
    int rc = term_pty_spawn(&pty_, path.c_str(), argv, nullptr, vt_screen_rows(screen_), vt_screen_cols(screen_));
    if (rc < 0) {
        ShowError(rc == -ENOSYS ? LoadStr(IDS_TERM_ERR_CONPTY)
                                : LoadStrWithArg(IDS_TERM_ERR_SPAWN, std::to_string(-rc).c_str()),
                  LoadStr(IDS_TERM_TITLE_SHELL));
        return false;
    }
    SetTimer(hwnd_, kTimer, 16, nullptr);
    return true;
}

bool TermWindow::StartSsh(const TermHost &host, const TermHost *jump)
{
    static TermWinSshArgv command;   // UI thread only
    TermSshCommandError error = TermBuildSshCommand(host, jump, false, &command);
    if (error != TermSshCommandError::None) {
        ShowError(TermSshErrorText(error), LoadStr(IDS_TERM_MENU_SSH), hwnd_);
        return false;
    }
    std::vector<std::string> env = TermSshEnvironment();
    // Every ssh prompt (password, passphrase, host key) comes through the app's own askpass.
    auth_ = std::make_unique<TermSshAuth>(host, jump, TermSshAuth::Accept::Quiet);
    auth_->SetOwner(hwnd_);
    if (!auth_->Prepare(&env)) {
        auth_.reset();
        ShowError(LoadStr(IDS_TERM_ERR_ASKPASS), LoadStr(IDS_TERM_MENU_SSH), hwnd_);
        return false;
    }
    std::vector<char *> envp;
    for (std::string &e : env)
        envp.push_back(e.data());
    envp.push_back(nullptr);
    int rc = term_pty_spawn(&pty_, command.argv[0], command.argv, envp.data(), vt_screen_rows(screen_),
                            vt_screen_cols(screen_));
    for (std::string &e : env)
        TermWipe(e);   // the block held the askpass token
    if (rc < 0) {
        auth_.reset();
        ShowError(rc == -ENOSYS ? LoadStr(IDS_TERM_ERR_CONPTY)
                                : LoadStrWithArg(IDS_TERM_ERR_SSH_SPAWN, std::to_string(-rc).c_str()),
                  LoadStr(IDS_TERM_MENU_SSH), hwnd_);
        return false;
    }
    SetTimer(hwnd_, kTimer, 16, nullptr);
    return true;
}

bool TermWindow::StartSerial(const TermPortInfo &port)
{
    serial_ = term_serial_open(port.path, &options_.config);
    if (serial_ < 0) {
        ShowError(LoadStrWithArg(IDS_TERM_ERR_SERIAL, std::to_string(-serial_).c_str()),
                  LoadStrWithArg(IDS_TERM_TITLE_SERIAL, port.name));
        return false;
    }
    term_serial_set_lines(serial_, options_.dtr, options_.rts);
    SetTimer(hwnd_, kTimer, 16, nullptr);
    return true;
}

LRESULT CALLBACK TermWindow::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TermWindow *self;
    if (msg == WM_NCCREATE) {
        self = static_cast<TermWindow *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
        g_windows.push_back(self);
    } else {
        self = reinterpret_cast<TermWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_CREATE:
        return self->view_.Create(
                   hwnd, self->screen_, [self](const std::string &b) { self->OnInput(b); },
                   [self](int r, int c) { self->OnGrid(r, c); },
                   [self](WPARAM vk) { return self->OnShortcut(vk); })
                   ? 0
                   : -1;
    case WM_SIZE:
        self->Layout(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_COMMAND:
        if (self->is_serial_)
            self->OnSerialCommand(LOWORD(wp));
        return 0;
    case WM_INITMENUPOPUP:
        if (self->is_serial_ && !HIWORD(lp))
            self->UpdateSerialMenu(reinterpret_cast<HMENU>(wp));
        return 0;
    case WM_DPICHANGED: {
        self->view_.SetDpi(HIWORD(wp));
        const RECT *r = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(self->view_.Handle());
        return 0;
    case WM_SYSCOMMAND:
        if (self->is_serial_ && ((wp & 0xFFF0) == IDM_TERM_CLEAR || (wp & 0xFFF0) == IDM_TERM_LOG)) {
            if ((wp & 0xFFF0) == IDM_TERM_CLEAR)
                self->Clear();
            else
                self->ToggleLog();
            return 0;
        }
        break;
    case WM_TIMER:
        if (wp == kTimer)
            self->Tick();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, kTimer);
        self->StopLog();
        self->plot_.Close();
        if (self->ui_font_)
            DeleteObject(self->ui_font_);
        self->ui_font_ = nullptr;
        if (self->auth_)
            self->auth_->Invalidate();   // a closed window never saves a secret
        term_pty_kill(&self->pty_);
        term_serial_close(self->serial_);
        return 0;
    case WM_NCDESTROY:
        g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), self), g_windows.end());
        self->hwnd_ = nullptr;
        if (!self->creating_)
            delete self;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool TermWindow::OnShortcut(WPARAM vk)
{
    if (!is_serial_)
        return false;
    if (vk == 'K')
        Clear();
    else if (vk == 'L')
        ToggleLog();
    else
        return false;
    return true;
}

void TermWindow::Clear()
{
    static const char kClear[] = "\x1b[2J\x1b[3J\x1b[H";
    vt_screen_feed(screen_, reinterpret_cast<const unsigned char *>(kClear), sizeof kClear - 1);
    view_.Reset();
}

void TermWindow::ToggleLog()
{
    if (log_ != INVALID_HANDLE_VALUE) {
        StopLog();
    } else {
        std::wstring path = PickLogPath(hwnd_);
        if (path.empty())
            return;
        log_ = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (log_ == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            wchar_t title[256] = L"";
            GetWindowTextW(hwnd_, title, 256);
            ShowError(LoadStrWithArg(IDS_TERM_ERR_LOG, std::to_string(err).c_str()), title, hwnd_);
            return;
        }
    }
    UpdateLogMenu();
}

void TermWindow::StopLog()
{
    if (log_ == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(log_);
    log_ = INVALID_HANDLE_VALUE;
    UpdateLogMenu();
}

void TermWindow::UpdateLogMenu()
{
    if (!hwnd_)
        return;
    if (HMENU menu = GetSystemMenu(hwnd_, FALSE))
        ModifyMenuW(menu, IDM_TERM_LOG, MF_BYCOMMAND | MF_STRING, IDM_TERM_LOG,
                    LoadStr(log_ != INVALID_HANDLE_VALUE ? IDS_TERM_MENU_LOG_STOP : IDS_TERM_MENU_LOG).c_str());
}

void TermWindow::OnGrid(int rows, int cols)
{
    if (!screen_ || vt_screen_resize(screen_, rows, cols) != 0)
        return;
    if (pty_.fd >= 0)
        term_pty_resize(&pty_, rows, cols);
}

void TermWindow::Tick()
{
    if (dead_)
        return;
    Flush();
    bool any = false;
    for (int i = 0; i < 8; i++) {
        long n = is_serial_ ? term_serial_read(serial_, buf_, sizeof buf_) : term_pty_read(&pty_, buf_, sizeof buf_);
        if (n == 0)
            break;
        if (n < 0) {
            End(LoadStr(is_serial_ ? IDS_TERM_MSG_DISCONNECTED
                                   : is_ssh_ ? IDS_TERM_MSG_SSH_CLOSED : IDS_TERM_MSG_EXITED));
            return;
        }
        if (log_ != INVALID_HANDLE_VALUE) {
            DWORD put = 0;
            if (!WriteFile(log_, buf_, static_cast<DWORD>(n), &put, nullptr) || put != static_cast<DWORD>(n))
                StopLog();   // disk full or gone: stop rather than keep a log with holes
        }
        if (is_serial_)
            FeedSerial(buf_, static_cast<size_t>(n));
        else
            vt_screen_feed(screen_, buf_, static_cast<size_t>(n));
        any = true;
    }
    if (!any)
        return;
    unsigned char reply[64];
    while (size_t k = vt_screen_take_reply(screen_, reply, sizeof reply))
        Write(std::string(reinterpret_cast<char *>(reply), k));
    view_.Refresh();
    plot_.Refresh();
}

void TermWindow::End(const std::wstring &message)
{
    dead_ = true;
    if (auth_) {
        // 255 is ssh's own failure (and what an unknown status counts as): nothing is saved then.
        int status = -1;
        if (term_pty_wait(&pty_, &status) != 1 || status < 0)
            status = 255;
        auth_->SshExited(status);
    }
    out_.clear();
    out_pos_ = 0;
    std::string text = "\r\n" + WideToUtf8(message) + "\r\n";
    vt_screen_feed(screen_, reinterpret_cast<const unsigned char *>(text.data()), text.size());
    view_.Refresh();
}

void TermWindow::OnInput(const std::string &bytes)
{
    if (dead_)
        return;
    if (!is_serial_) {
        Write(bytes);
        return;
    }
    static const char *const kEol[] = {"\r", "\n", "\r\n"};
    std::string out;
    for (char c : bytes) {
        if (c == '\r')
            out += kEol[std::clamp(options_.eol, 0, 2)];
        else
            out += c;
    }
    Write(out);
    if (options_.echo) {
        std::string echo;
        for (char c : bytes)
            echo += c == '\r' ? std::string("\r\n") : std::string(1, c);
        vt_screen_feed(screen_, reinterpret_cast<const unsigned char *>(echo.data()), echo.size());
        view_.Refresh();
    }
}

void TermWindow::Write(const std::string &bytes)
{
    if (dead_ || bytes.empty())
        return;
    out_.append(bytes);
    Flush();
}

// Sends what is pending, at most one budget per call; the rest waits for the next tick, so a
// big paste reaches a slow port whole without freezing the window.
void TermWindow::Flush()
{
    size_t budget = is_serial_ ? SerialWriteBudget(options_.config.baud) : kPtyWriteBudget;
    while (out_pos_ < out_.size() && budget > 0) {
        size_t n = std::min(out_.size() - out_pos_, budget);
        const unsigned char *p = reinterpret_cast<const unsigned char *>(out_.data()) + out_pos_;
        long put = is_serial_ ? term_serial_write(serial_, p, n) : term_pty_write(&pty_, p, n);
        if (put < 0) {   // the port or pipe is gone; the read side reports it
            out_.clear();
            out_pos_ = 0;
            return;
        }
        if (put == 0)    // not accepting now (flow control, write timeout): retry next tick
            break;
        out_pos_ += static_cast<size_t>(put);
        budget -= std::min(budget, static_cast<size_t>(put));
    }
    if (out_pos_ == out_.size()) {
        out_.clear();   // keeps its capacity
        out_pos_ = 0;
    } else if (out_pos_ > 65536) {
        out_.erase(0, out_pos_);
        out_pos_ = 0;
    }
}

// ---------------------------------------------------------------------------- serial extras

void TermWindow::AddSerialUi()
{
    HMENU bar = CreateMenu(), view = CreatePopupMenu(), macros = CreatePopupMenu();
    if (bar && view && macros) {
        AppendMenuW(view, MF_STRING, IDM_TERM_VIEW_TEXT, LoadStr(IDS_SERIAL_VIEW_TEXT).c_str());
        AppendMenuW(view, MF_STRING, IDM_TERM_VIEW_HEX, LoadStr(IDS_SERIAL_VIEW_HEX).c_str());
        AppendMenuW(view, MF_STRING, IDM_TERM_VIEW_MIXED, LoadStr(IDS_SERIAL_VIEW_MIXED).c_str());
        AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(view, MF_STRING, IDM_TERM_TIMESTAMPS, LoadStr(IDS_SERIAL_TIMESTAMPS).c_str());
        AppendMenuW(view, MF_STRING, IDM_TERM_PLOT, LoadStr(IDS_SERIAL_PLOT).c_str());
        for (int i = 0; i < kMacros; i++)
            AppendMenuW(macros, MF_STRING, IDM_TERM_MACRO_SEND_BASE + static_cast<UINT>(i), L"");
        AppendMenuW(macros, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < kMacros; i++)
            AppendMenuW(macros, MF_STRING, IDM_TERM_MACRO_SAVE_BASE + static_cast<UINT>(i),
                        LoadStrWithArg(IDS_SERIAL_MACRO_SAVE, std::to_string(i + 1).c_str()).c_str());
        AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(view), LoadStr(IDS_SERIAL_MENU_VIEW).c_str());
        AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(macros), LoadStr(IDS_SERIAL_MENU_MACROS).c_str());
        SetMenu(hwnd_, bar);
    }
    HINSTANCE instance = GetModuleHandleW(nullptr);
    auto child = [this, instance](const wchar_t *cls, const std::wstring &text, DWORD style, UINT id, DWORD ex) {
        return CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), instance, nullptr);
    };
    send_edit_ = child(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, IDC_TERM_SEND_EDIT, WS_EX_CLIENTEDGE);
    send_hex_ = child(L"BUTTON", LoadStr(IDS_SERIAL_HEX), BS_AUTOCHECKBOX | WS_TABSTOP, IDC_TERM_SEND_HEX, 0);
    send_button_ = child(L"BUTTON", LoadStr(IDS_SERIAL_SEND), BS_PUSHBUTTON | WS_TABSTOP, IDC_TERM_SEND_BUTTON, 0);
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof metrics;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, GetDpiForWindow(hwnd_)))
        ui_font_ = CreateFontIndirectW(&metrics.lfMessageFont);
    for (HWND w : {send_edit_, send_hex_, send_button_})
        if (w && ui_font_)
            SendMessageW(w, WM_SETFONT, reinterpret_cast<WPARAM>(ui_font_), TRUE);
    if (send_edit_) {
        SendMessageW(send_edit_, EM_SETLIMITTEXT, TERM_HISTORY_LEN - 1, 0);
        SetWindowSubclass(send_edit_, SendEditProc, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    term_history_init(&history_);
}

void TermWindow::Layout(int width, int height)
{
    int strip = 0;
    if (send_edit_) {
        int dpi = static_cast<int>(GetDpiForWindow(hwnd_));
        auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
        strip = std::min(px(kSendStrip), height / 2);
        int pad = px(4), button = px(84), check = px(64);
        int y = height - strip + pad, h = std::max(0, strip - 2 * pad);
        int edit = std::max(0, width - 4 * pad - button - check);
        MoveWindow(send_edit_, pad, y, edit, h, TRUE);
        MoveWindow(send_hex_, 2 * pad + edit, y, check, h, TRUE);
        MoveWindow(send_button_, width - pad - button, y, button, h, TRUE);
    }
    view_.Resize(width, std::max(0, height - strip));
}

// Up / Down walk the history, Enter sends, Escape goes back to the terminal.
LRESULT CALLBACK TermWindow::SendEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref)
{
    TermWindow *self = reinterpret_cast<TermWindow *>(ref);
    if (msg == WM_KEYDOWN && (wp == VK_UP || wp == VK_DOWN)) {
        const char *line = wp == VK_UP ? term_history_prev(&self->history_) : term_history_next(&self->history_);
        if (line) {
            SetWindowTextW(hwnd, Utf8ToWide(line).c_str());
            SendMessageW(hwnd, EM_SETSEL, 0x7FFF, 0x7FFF);
        }
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        self->SendBox(nullptr);
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        SetFocus(self->view_.Handle());
        return 0;
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == 0x1B))
        return 0;   // no beep for the keys handled above
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, SendEditProc, 1);
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void TermWindow::SendBox(const std::wstring *macro)
{
    if (dead_ || !send_edit_)
        return;
    std::wstring text;
    bool hex = false;
    if (macro) {
        // A macro keeps how it was saved: "H" + hex digits, or "T" + text.
        if (macro->empty())
            return;
        hex = (*macro)[0] == L'H';
        text = macro->substr(1);
    } else {
        wchar_t box[TERM_HISTORY_LEN] = L"";
        GetWindowTextW(send_edit_, box, TERM_HISTORY_LEN);
        text = box;
        hex = SendMessageW(send_hex_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    }
    std::string line = WideToUtf8(text), bytes;
    if (hex) {
        unsigned char raw[TERM_HISTORY_LEN];
        int n = term_hex_parse(line.c_str(), raw, sizeof raw);
        if (n < 0) {
            wchar_t title[256] = L"";
            GetWindowTextW(hwnd_, title, 256);
            MessageBoxW(hwnd_, LoadStr(IDS_SERIAL_ERR_HEX).c_str(), title, MB_OK | MB_ICONWARNING);
            return;
        }
        bytes.assign(reinterpret_cast<char *>(raw), static_cast<size_t>(n));
    } else {
        static const char *const kEol[] = {"\r", "\n", "\r\n"};
        bytes = line + kEol[std::clamp(options_.eol, 0, 2)];
    }
    if (!macro) {
        if (line.size() < TERM_HISTORY_LEN)
            term_history_push(&history_, line.c_str());
        SetWindowTextW(send_edit_, L"");
    }
    Write(bytes);
    if (options_.echo) {
        // Shown through the same view as received bytes, so hex stays hex.
        FeedSerial(reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size());
        view_.Refresh();
    }
}

void TermWindow::FeedSerial(const unsigned char *data, size_t n)
{
    plot_.Feed(data, n);
    if (rx_.mode == TERM_RXVIEW_TEXT && !timestamps_) {
        vt_screen_feed(screen_, data, n);
        return;
    }
    char stamp[TERM_RXVIEW_STAMP_MAX] = "";
    if (timestamps_) {
        SYSTEMTIME now;
        GetLocalTime(&now);
        std::snprintf(stamp, sizeof stamp, "%02u:%02u:%02u.%03u ", now.wHour, now.wMinute, now.wSecond,
                      now.wMilliseconds);
    }
    char out[256 * (TERM_RXVIEW_STAMP_MAX + 6)];
    while (n > 0) {
        size_t part = std::min<size_t>(n, 256);
        long k = term_rxview_format(&rx_, data, part, stamp, out, sizeof out);
        if (k > 0)
            vt_screen_feed(screen_, reinterpret_cast<const unsigned char *>(out), static_cast<size_t>(k));
        data += part;
        n -= part;
    }
}

void TermWindow::SetRxMode(TermRxMode mode)
{
    if (term_rxview_set_mode(&rx_, mode))
        vt_screen_feed(screen_, reinterpret_cast<const unsigned char *>("\r\n"), 2);
    view_.Refresh();
}

std::wstring TermWindow::Macro(int index) const
{
    wchar_t value[TERM_HISTORY_LEN + 2] = L"";
    DWORD size = sizeof value - sizeof(wchar_t);
    std::wstring name = L"Macro" + std::to_wstring(index + 1);
    if (options_.settings_key.empty() ||
        RegGetValueW(HKEY_CURRENT_USER, options_.settings_key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, value,
                     &size) != ERROR_SUCCESS)
        return std::wstring();
    std::wstring macro = value;
    return !macro.empty() && (macro[0] == L'H' || macro[0] == L'T') ? macro : std::wstring();
}

void TermWindow::SaveMacro(int index)
{
    wchar_t box[TERM_HISTORY_LEN] = L"";
    GetWindowTextW(send_edit_, box, TERM_HISTORY_LEN);
    bool hex = SendMessageW(send_hex_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring name = L"Macro" + std::to_wstring(index + 1);
    HKEY key;
    if (options_.settings_key.empty() ||
        RegCreateKeyExW(HKEY_CURRENT_USER, options_.settings_key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        return;
    if (!box[0]) {
        RegDeleteValueW(key, name.c_str());   // saving an empty box clears the macro
    } else {
        std::wstring value = (hex ? L"H" : L"T") + std::wstring(box);
        RegSetValueExW(key, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(key);
}

void TermWindow::UpdateSerialMenu(HMENU menu)
{
    CheckMenuRadioItem(menu, IDM_TERM_VIEW_TEXT, IDM_TERM_VIEW_MIXED,
                       rx_.mode == TERM_RXVIEW_HEX ? IDM_TERM_VIEW_HEX
                                                   : rx_.mode == TERM_RXVIEW_MIXED ? IDM_TERM_VIEW_MIXED
                                                                                   : IDM_TERM_VIEW_TEXT,
                       MF_BYCOMMAND);
    CheckMenuItem(menu, IDM_TERM_TIMESTAMPS, MF_BYCOMMAND | (timestamps_ ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(menu, IDM_TERM_PLOT, MF_BYCOMMAND | (plot_.IsOpen() ? MF_CHECKED : MF_UNCHECKED));
    for (int i = 0; i < kMacros; i++) {
        UINT id = IDM_TERM_MACRO_SEND_BASE + static_cast<UINT>(i);
        std::wstring macro = Macro(i);
        std::wstring label = std::to_wstring(i + 1) + L"  ";
        if (macro.empty()) {
            label += LoadStr(IDS_SERIAL_MACRO_EMPTY);
        } else {
            std::wstring shown = macro.substr(1, 40);
            for (wchar_t &c : shown)
                if (c == L'&' || c == L'\t')
                    c = L' ';   // no menu accelerator or column from the macro text
            label += shown;
        }
        ModifyMenuW(menu, id, MF_BYCOMMAND | MF_STRING | (macro.empty() || dead_ ? MF_GRAYED : MF_ENABLED), id,
                    label.c_str());
    }
}

void TermWindow::OnSerialCommand(UINT id)
{
    if (id == IDM_TERM_VIEW_TEXT) {
        SetRxMode(TERM_RXVIEW_TEXT);
    } else if (id == IDM_TERM_VIEW_HEX) {
        SetRxMode(TERM_RXVIEW_HEX);
    } else if (id == IDM_TERM_VIEW_MIXED) {
        SetRxMode(TERM_RXVIEW_MIXED);
    } else if (id == IDM_TERM_TIMESTAMPS) {
        timestamps_ = !timestamps_;
    } else if (id == IDM_TERM_PLOT) {
        if (plot_.IsOpen()) {
            plot_.Close();
        } else {
            wchar_t title[256] = L"";
            GetWindowTextW(hwnd_, title, 256);
            plot_.Open(hwnd_, LoadStrWithArg(IDS_SERIAL_PLOT_TITLE, WideToUtf8(title).c_str()));
        }
    } else if (id == IDC_TERM_SEND_BUTTON) {
        SendBox(nullptr);
        SetFocus(send_edit_);
    } else if (id >= IDM_TERM_MACRO_SEND_BASE && id < IDM_TERM_MACRO_SEND_BASE + kMacros) {
        std::wstring macro = Macro(static_cast<int>(id - IDM_TERM_MACRO_SEND_BASE));
        SendBox(&macro);
    } else if (id >= IDM_TERM_MACRO_SAVE_BASE && id < IDM_TERM_MACRO_SAVE_BASE + kMacros) {
        SaveMacro(static_cast<int>(id - IDM_TERM_MACRO_SAVE_BASE));
    }
}

} // namespace tmt
