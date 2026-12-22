// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermSftpWindow.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cwchar>

#include "Strings.h"
#include "resource.h"

extern "C" {
#include "sftp_path.h"
}

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtTermSftpWindow";
constexpr UINT kEventMessage = WM_APP + 1;
constexpr UINT kAskMessage = WM_APP + 2;
constexpr UINT_PTR kProgressTimer = 1;
enum : int {
    kIdLocalUp = 100, kIdRemoteUp, kIdLocalList, kIdRemoteList, kIdUpload, kIdDownload, kIdRefresh, kIdCancel
};

std::vector<TermSftpWindow *> g_windows;

std::wstring FormatSize(uint64_t bytes)
{
    static const wchar_t *const units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        unit++;
    }
    wchar_t out[32];
    swprintf(out, 32, unit == 0 ? L"%.0f %ls" : L"%.1f %ls", value, units[unit]);
    return out;
}

std::wstring FormatTime(const FILETIME &utc)
{
    SYSTEMTIME st, local;
    if ((utc.dwLowDateTime == 0 && utc.dwHighDateTime == 0) || !FileTimeToSystemTime(&utc, &st) ||
        !SystemTimeToTzSpecificLocalTime(nullptr, &st, &local))
        return std::wstring();
    wchar_t date[64] = L"", time[64] = L"";
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date, 64, nullptr);
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, 64);
    return std::wstring(date) + L" " + time;
}

FILETIME UnixToFileTime(uint32_t seconds)
{
    ULARGE_INTEGER t;
    t.QuadPart = seconds ? static_cast<ULONGLONG>(seconds) * 10000000ULL + 116444736000000000ULL : 0;
    return FILETIME{t.LowPart, t.HighPart};
}

// A server name or message for display only: bytes that are not UTF-8 show as U+FFFD, control
// characters as spaces. The bytes used for the server are never taken from this.
std::wstring ForDisplay(const std::string &bytes)
{
    std::wstring out;
    if (!bytes.empty()) {
        int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        if (n > 0) {
            out.resize(static_cast<size_t>(n));
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), out.data(), n);
        }
    }
    for (wchar_t &c : out)
        if (c < 0x20 || c == 0x7F)
            c = L' ';
    return out;
}

std::string Narrow(const std::wstring &wide)
{
    return WideToUtf8(wide);
}

std::wstring StartFolder()
{
    std::wstring dir;
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path)) && path)
        dir = path;
    if (path)
        CoTaskMemFree(path);
    while (dir.size() > 2 && dir.back() == L'\\')
        dir.pop_back();
    DWORD attrs = dir.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
        dir.clear();
    return dir;
}

HWND MakeChild(HWND parent, const wchar_t *cls, const std::wstring &text, DWORD style, int id, DWORD ex = 0)
{
    return CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
}

void AddColumn(HWND list, int index, UINT text_id, int width, int format)
{
    std::wstring text = LoadStr(text_id);
    LVCOLUMNW col = {};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    col.pszText = text.data();
    col.cx = width;
    col.fmt = format;
    col.iSubItem = index;
    SendMessageW(list, LVM_INSERTCOLUMNW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&col));
}

std::vector<int> Selected(HWND list)
{
    std::vector<int> out;
    for (int i = -1; (i = static_cast<int>(SendMessageW(list, LVM_GETNEXTITEM, static_cast<WPARAM>(i),
                                                         LVNI_SELECTED))) >= 0;)
        out.push_back(i);
    return out;
}

void SetCount(HWND list, size_t count)
{
    SendMessageW(list, LVM_SETITEMSTATE, static_cast<WPARAM>(-1), 0);
    LVITEMW clear = {};
    clear.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    SendMessageW(list, LVM_SETITEMSTATE, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(&clear));
    SendMessageW(list, LVM_SETITEMCOUNT, count, 0);
    InvalidateRect(list, nullptr, TRUE);
}

} // namespace

bool TermSftpWindow::Open(const TermHost &host, const TermHost *jump)
{
    static bool registered = false;
    if (!registered) {
        INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
        InitCommonControlsEx(&icc);
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_TMT_APP));
        wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
        wc.lpszClassName = kClass;
        if (!RegisterClassW(&wc))
            return false;
        registered = true;
    }
    TermSftpWindow *self = new TermSftpWindow();
    std::wstring title = LoadStrWithArg(IDS_SFTP_TITLE, Narrow(TermHostStore::DisplayName(host)).c_str());
    self->creating_ = true;   // a failed create destroys the window; this function then owns the object
    self->hwnd_ = CreateWindowExW(0, kClass, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                                  CW_USEDEFAULT, 980, 600, nullptr, nullptr, GetModuleHandleW(nullptr), self);
    self->creating_ = false;
    if (!self->hwnd_) {
        delete self;
        return false;
    }
    int dpi = static_cast<int>(GetDpiForWindow(self->hwnd_));
    if (dpi != 96)
        SetWindowPos(self->hwnd_, nullptr, 0, 0, MulDiv(980, dpi, 96), MulDiv(600, dpi, 96),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (!self->Start(host, jump)) {
        DestroyWindow(self->hwnd_);   // deletes self
        return false;
    }
    ShowWindow(self->hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(self->hwnd_);
    return true;
}

void TermSftpWindow::CloseAll()
{
    std::vector<TermSftpWindow *> open = g_windows;
    for (TermSftpWindow *w : open)
        DestroyWindow(w->hwnd_);
}

bool TermSftpWindow::Start(const TermHost &host, const TermHost *jump)
{
    std::wstring title = LoadStr(IDS_TERM_MENU_SFTP);
    auto command = std::make_unique<TermWinSshArgv>();
    TermSshCommandError error = TermBuildSshCommand(host, jump, true, command.get());
    if (error != TermSshCommandError::None) {
        MessageBoxW(nullptr, TermSshErrorText(error).c_str(), title.c_str(), MB_OK | MB_ICONERROR);
        return false;
    }
    std::vector<std::string> env = TermSshEnvironment();
    // Every ssh prompt (password, passphrase, host key) comes through the app's own askpass.
    auth_ = std::make_unique<TermSshAuth>(host, jump, TermSshAuth::Accept::Signal);
    auth_->SetOwner(hwnd_);
    if (!auth_->Prepare(&env)) {
        auth_.reset();
        MessageBoxW(nullptr, LoadStr(IDS_TERM_ERR_ASKPASS).c_str(), title.c_str(), MB_OK | MB_ICONERROR);
        return false;
    }
    DWORD rc = worker_.Start(*command, env, hwnd_, kEventMessage, kAskMessage);
    for (std::string &e : env)
        TermWipe(e);   // the block held the askpass token
    if (rc != 0) {
        auth_.reset();
        MessageBoxW(nullptr, LoadStrWithArg(IDS_TERM_ERR_SSH_SPAWN, std::to_string(rc).c_str()).c_str(), title.c_str(),
                    MB_OK | MB_ICONERROR);
        return false;
    }
    SetStatus(LoadStr(IDS_SFTP_ST_CONNECTING));
    LoadLocal(StartFolder());
    UpdateButtons();
    return true;
}

void TermSftpWindow::CreateControls()
{
    const DWORD button = BS_PUSHBUTTON | WS_TABSTOP;
    const DWORD label = SS_NOPREFIX | SS_CENTERIMAGE;
    const DWORD list = LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_TABSTOP;
    local_up_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_UP), button, kIdLocalUp);
    local_path_ = MakeChild(hwnd_, L"STATIC", L"", label | SS_PATHELLIPSIS, 0);
    local_list_ = MakeChild(hwnd_, WC_LISTVIEWW, L"", list, kIdLocalList, WS_EX_CLIENTEDGE);
    remote_up_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_UP), button, kIdRemoteUp);
    remote_path_ = MakeChild(hwnd_, L"STATIC", L"", label | SS_ENDELLIPSIS, 0);
    remote_list_ = MakeChild(hwnd_, WC_LISTVIEWW, L"", list, kIdRemoteList, WS_EX_CLIENTEDGE);
    upload_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_UPLOAD), button, kIdUpload);
    download_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_DOWNLOAD), button, kIdDownload);
    refresh_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_REFRESH), button, kIdRefresh);
    cancel_ = MakeChild(hwnd_, L"BUTTON", LoadStr(IDS_SFTP_BTN_CANCEL), button, kIdCancel);
    progress_ = MakeChild(hwnd_, PROGRESS_CLASSW, L"", 0, 0);
    status_ = MakeChild(hwnd_, L"STATIC", L"", label | SS_ENDELLIPSIS, 0);
    SendMessageW(progress_, PBM_SETRANGE32, 0, 1000);

    // The system's small icons for "a folder" and "a file" (by attribute; no file is opened).
    SHFILEINFOW info = {};
    HIMAGELIST images = reinterpret_cast<HIMAGELIST>(
        SHGetFileInfoW(L"folder", FILE_ATTRIBUTE_DIRECTORY, &info, sizeof info,
                       SHGFI_USEFILEATTRIBUTES | SHGFI_SYSICONINDEX | SHGFI_SMALLICON));
    icon_folder_ = info.iIcon;
    SHGetFileInfoW(L"file", FILE_ATTRIBUTE_NORMAL, &info, sizeof info,
                   SHGFI_USEFILEATTRIBUTES | SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
    icon_file_ = info.iIcon;
    int dpi = static_cast<int>(GetDpiForWindow(hwnd_));
    for (HWND view : {local_list_, remote_list_}) {
        SendMessageW(view, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        if (images)
            SendMessageW(view, LVM_SETIMAGELIST, LVSIL_SMALL, reinterpret_cast<LPARAM>(images));
        AddColumn(view, 0, IDS_SFTP_COL_NAME, MulDiv(240, dpi, 96), LVCFMT_LEFT);
        AddColumn(view, 1, IDS_SFTP_COL_SIZE, MulDiv(80, dpi, 96), LVCFMT_RIGHT);
        AddColumn(view, 2, IDS_SFTP_COL_MODIFIED, MulDiv(120, dpi, 96), LVCFMT_LEFT);
    }
    ApplyFont();
}

void TermSftpWindow::ApplyFont()
{
    UINT dpi = GetDpiForWindow(hwnd_);
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof metrics;
    HFONT font = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi))
        font = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!font)
        return;
    for (HWND child : {local_up_, local_path_, local_list_, remote_up_, remote_path_, remote_list_, upload_, download_,
                       refresh_, cancel_, status_})
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (font_)
        DeleteObject(font_);
    font_ = font;
}

void TermSftpWindow::Layout()
{
    if (!local_list_)
        return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int dpi = static_cast<int>(GetDpiForWindow(hwnd_));
    auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    int margin = px(8), row = px(26), button = px(110), up = px(56);
    int width = rc.right - rc.left, height = rc.bottom - rc.top;
    int half = (width - 3 * margin) / 2;
    int left = margin, right = margin * 2 + half;
    int top = margin;
    int bottom_rows = 2 * row + 3 * margin;
    int list_top = top + row + margin / 2;
    int list_height = std::max(px(40), height - list_top - bottom_rows);
    HDWP dwp = BeginDeferWindowPos(12);
    auto place = [&dwp](HWND w, int x, int y, int cx, int cy) {
        if (dwp)
            dwp = DeferWindowPos(dwp, w, nullptr, x, y, std::max(0, cx), std::max(0, cy), SWP_NOZORDER | SWP_NOACTIVATE);
    };
    place(local_up_, left, top, up, row);
    place(local_path_, left + up + margin, top, half - up - margin, row);
    place(local_list_, left, list_top, half, list_height);
    place(remote_up_, right, top, up, row);
    place(remote_path_, right + up + margin, top, half - up - margin, row);
    place(remote_list_, right, list_top, half, list_height);
    int y = list_top + list_height + margin;
    place(upload_, left, y, button, row);
    place(download_, left + button + margin, y, button, row);
    place(refresh_, left + 2 * (button + margin), y, button, row);
    place(cancel_, width - margin - button, y, button, row);
    place(progress_, left + 3 * (button + margin), y + px(5), width - 5 * margin - 4 * button - margin, row - px(10));
    place(status_, left, y + row + margin, width - 2 * margin, row);
    if (dwp)
        EndDeferWindowPos(dwp);
}

void TermSftpWindow::SetStatus(const std::wstring &text)
{
    SetWindowTextW(status_, text.c_str());
}

void TermSftpWindow::UpdateButtons()
{
    bool idle = ready_ && !closed_ && !busy_ && !listing_;
    EnableWindow(local_up_, !busy_ && !local_dir_.empty());
    EnableWindow(remote_up_, idle && remote_dir_ != "/");
    EnableWindow(upload_, idle && !local_dir_.empty());
    EnableWindow(download_, idle && !local_dir_.empty());
    EnableWindow(refresh_, !busy_);
    EnableWindow(cancel_, busy_);
    ShowWindow(progress_, busy_ ? SW_SHOWNA : SW_HIDE);
}

void TermSftpWindow::LoadLocal(const std::wstring &dir)
{
    std::vector<TermLocalEntry> entries;
    if (dir.empty()) {
        // The drives of this PC.
        wchar_t drives[512];
        DWORD n = GetLogicalDriveStringsW(511, drives);
        for (const wchar_t *p = drives; n > 0 && n < 511 && *p; p += wcslen(p) + 1) {
            TermLocalEntry e;
            e.name.assign(p, 2);   // "C:"
            e.dir = true;
            entries.push_back(std::move(e));
        }
    } else {
        WIN32_FIND_DATAW fd;
        HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND) {
            SetStatus(LoadStrWithArg(IDS_SFTP_ERR_LOCAL, std::to_string(GetLastError()).c_str()));
            return;   // stay where we were
        }
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                    continue;
                TermLocalEntry e;
                e.name = fd.cFileName;
                e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                e.size = e.dir ? 0 : (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
                e.mtime = fd.ftLastWriteTime;
                entries.push_back(std::move(e));
            } while (FindNextFileW(find, &fd));
            FindClose(find);
        }
        std::sort(entries.begin(), entries.end(), [](const TermLocalEntry &a, const TermLocalEntry &b) {
            if (a.dir != b.dir)
                return a.dir;
            int order = CompareStringOrdinal(a.name.data(), static_cast<int>(a.name.size()), b.name.data(),
                                             static_cast<int>(b.name.size()), TRUE);
            return order == CSTR_LESS_THAN;
        });
    }
    local_dir_ = dir;
    local_ = std::move(entries);
    std::wstring shown = dir.empty() ? LoadStr(IDS_SFTP_THIS_PC) : (dir.size() == 2 ? dir + L"\\" : dir);
    SetWindowTextW(local_path_, shown.c_str());
    SetCount(local_list_, local_.size());
    UpdateButtons();
}

void TermSftpWindow::LocalUp()
{
    if (local_dir_.empty() || busy_)
        return;
    size_t slash = local_dir_.find_last_of(L'\\');
    // Above a drive root, and above a network share, is the list of drives.
    bool unc = local_dir_.rfind(L"\\\\", 0) == 0;
    if (slash == std::wstring::npos || (unc && std::count(local_dir_.begin(), local_dir_.end(), L'\\') <= 3))
        LoadLocal(std::wstring());
    else
        LoadLocal(local_dir_.substr(0, slash));
}

void TermSftpWindow::RequestRemote(const std::string &dir)
{
    if (!ready_ || closed_ || busy_ || listing_ || dir.empty())
        return;
    listing_ = true;
    SetStatus(LoadStr(IDS_SFTP_ST_LISTING));
    worker_.List(dir);
    UpdateButtons();
}

void TermSftpWindow::RemoteUp()
{
    char parent[SFTP_MAX_PATH + 1];
    if (sftp_path_parent(remote_dir_.c_str(), parent, sizeof parent) > 0)
        RequestRemote(parent);
}

void TermSftpWindow::Activate(bool remote, int index)
{
    if (busy_ || index < 0)
        return;
    if (remote) {
        if (static_cast<size_t>(index) >= remote_.size() || remote_[static_cast<size_t>(index)].kind != SFTP_KIND_DIR)
            return;   // only real folders open: a link is never followed
        const std::string &name = remote_[static_cast<size_t>(index)].name;
        char path[SFTP_MAX_PATH + 1];
        int n = sftp_path_join(remote_dir_.c_str(), reinterpret_cast<const unsigned char *>(name.data()), name.size(),
                               path, sizeof path);
        if (n > 0)
            RequestRemote(std::string(path, static_cast<size_t>(n)));
    } else {
        if (static_cast<size_t>(index) >= local_.size() || !local_[static_cast<size_t>(index)].dir)
            return;
        const std::wstring &name = local_[static_cast<size_t>(index)].name;
        LoadLocal(local_dir_.empty() ? name : local_dir_ + L"\\" + name);
    }
}

void TermSftpWindow::Upload()
{
    if (!ready_ || closed_ || busy_ || listing_ || local_dir_.empty())
        return;
    std::vector<TermLocalEntry> picked;
    for (int i : Selected(local_list_))
        if (static_cast<size_t>(i) < local_.size())
            picked.push_back(local_[static_cast<size_t>(i)]);
    if (picked.empty()) {
        SetStatus(LoadStr(IDS_SFTP_ST_PICK));
        return;
    }
    busy_ = true;
    SendMessageW(progress_, PBM_SETPOS, 0, 0);
    SetTimer(hwnd_, kProgressTimer, 150, nullptr);
    worker_.Upload(local_dir_, std::move(picked), remote_dir_);
    UpdateButtons();
}

void TermSftpWindow::Download()
{
    if (!ready_ || closed_ || busy_ || listing_ || local_dir_.empty())
        return;
    std::vector<TermSftpEntry> picked;
    for (int i : Selected(remote_list_))
        if (static_cast<size_t>(i) < remote_.size())
            picked.push_back(remote_[static_cast<size_t>(i)]);
    if (picked.empty()) {
        SetStatus(LoadStr(IDS_SFTP_ST_PICK));
        return;
    }
    busy_ = true;
    SendMessageW(progress_, PBM_SETPOS, 0, 0);
    SetTimer(hwnd_, kProgressTimer, 150, nullptr);
    worker_.Download(remote_dir_, std::move(picked), local_dir_);
    UpdateButtons();
}

void TermSftpWindow::OnTimer()
{
    TermSftpProgress p = worker_.Progress();
    if (!busy_ || !p.active)
        return;
    int pos = p.bytes_total > 0
                  ? static_cast<int>(std::min<uint64_t>(1000, p.bytes_done * 1000 / p.bytes_total))
                  : 0;
    SendMessageW(progress_, PBM_SETPOS, static_cast<WPARAM>(pos), 0);
    std::string files = std::to_string(p.files_done) + "/" + std::to_string(p.files_total);
    std::string bytes = Narrow(FormatSize(p.bytes_done) + L" / " + FormatSize(std::max(p.bytes_done, p.bytes_total)));
    SetStatus(LoadStrWithArgs3(IDS_SFTP_ST_TRANSFER, Narrow(p.current).c_str(), files.c_str(), bytes.c_str()));
}

void TermSftpWindow::OnEvent(TermSftpEvent *event)
{
    std::unique_ptr<TermSftpEvent> e(event);
    switch (e->type) {
    case TermSftpEvent::Ready:
        ready_ = true;
        if (auth_)
            auth_->Commit();   // the server answered: the secret ssh was given is right
        SetStatus(LoadStr(IDS_SFTP_ST_READY));
        RequestRemote(e->remote_dir);
        break;
    case TermSftpEvent::Listed:
        listing_ = false;
        remote_dir_ = e->remote_dir;
        remote_ = std::move(e->entries);
        std::sort(remote_.begin(), remote_.end(), [](const TermSftpEntry &a, const TermSftpEntry &b) {
            bool da = a.kind == SFTP_KIND_DIR, db = b.kind == SFTP_KIND_DIR;
            return da != db ? da : a.name < b.name;
        });
        SetWindowTextW(remote_path_, ForDisplay(remote_dir_).c_str());
        SetCount(remote_list_, remote_.size());
        if (!busy_)
            SetStatus(LoadStr(IDS_SFTP_ST_READY));
        break;
    case TermSftpEvent::ListFailed:
        listing_ = false;
        SetStatus(LoadStrWithArg(IDS_SFTP_ERR_LIST, Narrow(e->text).c_str()));
        break;
    case TermSftpEvent::TransferDone: {
        busy_ = false;
        KillTimer(hwnd_, kProgressTimer);
        std::wstring text;
        if (e->cancelled)
            text = LoadStr(IDS_SFTP_ST_CANCELLED);
        else if (!e->ok)
            text = LoadStrWithArg(IDS_SFTP_ST_FAILED, Narrow(e->text).c_str());
        else
            text = LoadStrWithArg(IDS_SFTP_ST_DONE, std::to_string(e->files).c_str());
        if (e->partial)   // an upload that could not be finished or taken back
            text = LoadStrWithArg(IDS_SFTP_ST_PARTIAL, Narrow(text).c_str());
        if (e->skipped > 0)
            text += L" " + LoadStrWithArg(IDS_SFTP_ST_SKIPPED, std::to_string(e->skipped).c_str());
        LoadLocal(local_dir_);
        SetStatus(text);
        if (!remote_dir_.empty()) {
            listing_ = true;   // keep the result on screen: no "reading folder" text
            worker_.List(remote_dir_);
        }
        break;
    }
    case TermSftpEvent::Closed: {
        bool was_ready = ready_;
        closed_ = true;
        busy_ = listing_ = false;
        KillTimer(hwnd_, kProgressTimer);
        if (auth_)
            auth_->SshExited(e->exit_code);
        std::wstring why = e->text;
        for (wchar_t &c : why)
            if ((c < 0x20 && c != L'\n') || c == 0x7F)
                c = L' ';
        while (!why.empty() && (why.back() == L'\n' || why.back() == L' '))
            why.pop_back();
        SetStatus(LoadStr(IDS_SFTP_ST_CLOSED));
        UpdateButtons();
        if (!was_ready) {
            // Never connected: show what ssh itself said (its words, not interpreted).
            std::wstring text = LoadStr(IDS_SFTP_ERR_CONNECT);
            if (!why.empty())
                text += L"\n\n" + why;
            MessageBoxW(hwnd_, text.c_str(), LoadStr(IDS_TERM_MENU_SFTP).c_str(), MB_OK | MB_ICONERROR);
        }
        return;
    }
    }
    UpdateButtons();
}

LRESULT TermSftpWindow::OnNotify(NMHDR *header)
{
    bool remote = header->idFrom == kIdRemoteList;
    if (header->idFrom != kIdLocalList && !remote)
        return 0;
    switch (header->code) {
    case LVN_GETDISPINFOW: {
        LVITEMW &item = reinterpret_cast<NMLVDISPINFOW *>(header)->item;
        size_t index = static_cast<size_t>(item.iItem);
        bool dir = false, sized = false;
        uint64_t size = 0;
        FILETIME mtime = {};
        cell_.clear();
        if (remote) {
            if (item.iItem < 0 || index >= remote_.size())
                return 0;
            const TermSftpEntry &e = remote_[index];
            dir = e.kind == SFTP_KIND_DIR;
            sized = e.has_size && e.kind == SFTP_KIND_FILE;
            size = e.size;
            mtime = UnixToFileTime(e.mtime);
            if (item.iSubItem == 0)
                cell_ = ForDisplay(e.name);
        } else {
            if (item.iItem < 0 || index >= local_.size())
                return 0;
            const TermLocalEntry &e = local_[index];
            dir = e.dir;
            sized = !e.dir;
            size = e.size;
            mtime = e.mtime;
            if (item.iSubItem == 0)
                cell_ = e.name;
        }
        if (item.iSubItem == 1 && sized)
            cell_ = FormatSize(size);
        else if (item.iSubItem == 2)
            cell_ = FormatTime(mtime);
        if (item.mask & LVIF_TEXT)
            item.pszText = cell_.data();
        if (item.mask & LVIF_IMAGE)
            item.iImage = dir ? icon_folder_ : icon_file_;
        return 0;
    }
    case LVN_ITEMACTIVATE:
        Activate(remote, reinterpret_cast<NMITEMACTIVATE *>(header)->iItem);
        return 0;
    case LVN_KEYDOWN: {
        WORD key = reinterpret_cast<NMLVKEYDOWN *>(header)->wVKey;
        if (key == VK_BACK) {
            if (remote)
                RemoteUp();
            else
                LocalUp();
        } else if (key == VK_F5) {
            SendMessageW(hwnd_, WM_COMMAND, kIdRefresh, 0);
        }
        return 0;
    }
    }
    return 0;
}

LRESULT CALLBACK TermSftpWindow::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    TermSftpWindow *self;
    if (msg == WM_NCCREATE) {
        self = static_cast<TermSftpWindow *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
        g_windows.push_back(self);
    } else {
        self = reinterpret_cast<TermSftpWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_CREATE:
        self->CreateControls();
        return 0;
    case WM_SIZE:
        self->Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        int dpi = static_cast<int>(GetDpiForWindow(hwnd));
        MINMAXINFO *info = reinterpret_cast<MINMAXINFO *>(lp);
        info->ptMinTrackSize.x = MulDiv(720, dpi, 96);
        info->ptMinTrackSize.y = MulDiv(320, dpi, 96);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = reinterpret_cast<const RECT *>(lp);
        self->ApplyFont();
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        self->Layout();
        return 0;
    }
    case WM_SETFOCUS:
        if (self->local_list_)
            SetFocus(self->local_list_);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case kIdLocalUp:  self->LocalUp(); break;
        case kIdRemoteUp: self->RemoteUp(); break;
        case kIdUpload:   self->Upload(); break;
        case kIdDownload: self->Download(); break;
        case kIdCancel:
            if (self->busy_)
                self->worker_.CancelTransfer();
            break;
        case kIdRefresh:
            if (!self->busy_) {
                self->LoadLocal(self->local_dir_);
                self->RequestRemote(self->remote_dir_);
            }
            break;
        }
        return 0;
    case WM_NOTIFY:
        return self->OnNotify(reinterpret_cast<NMHDR *>(lp));
    case WM_TIMER:
        if (wp == kProgressTimer)
            self->OnTimer();
        return 0;
    case kEventMessage:
        self->OnEvent(reinterpret_cast<TermSftpEvent *>(lp));
        return 0;
    case kAskMessage: {
        // The worker waits for this answer; it applies to the rest of the transfer.
        std::wstring text = LoadStrWithArg(IDS_SFTP_ASK_REPLACE, Narrow(self->worker_.Question()).c_str());
        int choice = MessageBoxW(hwnd, text.c_str(), LoadStr(IDS_TERM_MENU_SFTP).c_str(),
                                 MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (!IsWindow(hwnd))
            return 0;   // closed while the question was open: the window object is gone
        self->worker_.Answer(choice == IDYES ? TermSftpAnswer::Replace
                                             : choice == IDNO ? TermSftpAnswer::Skip : TermSftpAnswer::Cancel);
        return 0;
    }
    case WM_DESTROY: {
        KillTimer(hwnd, kProgressTimer);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);   // no message reaches the object from here on
        if (self->auth_)
            self->auth_->Invalidate();   // a closed window never saves a secret
        self->worker_.Stop();
        // Events posted before the worker ended were never delivered: free them.
        MSG pending;
        while (PeekMessageW(&pending, hwnd, kEventMessage, kEventMessage, PM_REMOVE))
            delete reinterpret_cast<TermSftpEvent *>(pending.lParam);
        self->auth_.reset();
        if (self->font_)
            DeleteObject(self->font_);
        g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), self), g_windows.end());
        self->hwnd_ = nullptr;
        if (!self->creating_)
            delete self;
        return 0;
    }
    case WM_NCDESTROY:
        // Only reached with the object still attached when creation failed before WM_DESTROY.
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), self), g_windows.end());
        self->hwnd_ = nullptr;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace tmt
