// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SweepWindow.h"

#include <shlobj.h>
#include <shlwapi.h>
#include <uxtheme.h>

#include <initializer_list>
#include <thread>
#include <utility>

#include "Strings.h"
#include "resource.h"

namespace tmt {
namespace {

const wchar_t kClass[] = L"TmtSweepWindow";
const UINT kMsgScanDone = WM_APP + 1;          // lParam: ScanResult *
const UINT kMsgUninstallExited = WM_APP + 2;   // wParam: uninstall serial
const UINT kMsgRecheck = WM_APP + 3;
const UINT kMsgIconsDone = WM_APP + 4;         // lParam: IconResult *
const UINT kMsgRemoveDone = WM_APP + 5;        // lParam: SweepRemoveResult *
const int kListLines = 15;                     // rows named in a report before "... and N more"

enum ControlId { kIdSearch = 100, kIdApps, kIdChoose, kIdRefresh, kIdItems, kIdSelectAll, kIdUninstall, kIdRemove };

struct ScanResult {
    unsigned generation = 0;
    std::vector<SweepItem> items;
};

struct IconRequest {
    size_t app = 0;   // index into the program list the icons were asked for
    std::wstring path;
    int index = 0;
};

struct IconResult {
    unsigned generation = 0;
    std::vector<std::pair<size_t, HICON>> icons;   // ours to destroy
};

void DestroyIcons(IconResult *result)
{
    for (const auto &entry : result->icons)
        DestroyIcon(entry.second);
    delete result;
}

// Fills the %ls placeholders of a string resource in order, whatever the length of the values.
std::wstring Fmt(unsigned id, std::initializer_list<std::wstring> values)
{
    std::wstring format = LoadStr(id), out;
    auto value = values.begin();
    size_t from = 0;
    for (;;) {
        size_t at = format.find(L"%ls", from);
        if (at == std::wstring::npos || value == values.end())
            break;
        out.append(format, from, at - from);
        out += *value++;
        from = at + 3;
    }
    out.append(format, from, std::wstring::npos);
    return out;
}

// At most kListLines rows, one per line.
std::wstring Lines(const std::vector<std::wstring> &rows)
{
    std::wstring out;
    size_t shown = rows.size() > static_cast<size_t>(kListLines) ? static_cast<size_t>(kListLines) : rows.size();
    for (size_t i = 0; i < shown; i++)
        out += rows[i] + L"\n";
    if (rows.size() > shown)
        out += Fmt(IDS_SWEEP_CONFIRM_MORE, { std::to_wstring(rows.size() - shown) }) + L"\n";
    return out;
}

// Every row, one per line: what is removed is named in full.
std::wstring AllLines(const std::vector<std::wstring> &rows)
{
    std::wstring out;
    for (const std::wstring &row : rows)
        out += row + L"\n";
    return out;
}

// ---- The removal confirmation: a dialog of its own with a scrolling list of every row ----

enum ConfirmId { kIdConfirmHeading = 200, kIdConfirmList };

struct ConfirmText {
    std::wstring heading, body;
};

INT_PTR CALLBACK ConfirmProc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG: {
        const ConfirmText *text = reinterpret_cast<const ConfirmText *>(lp);
        SetWindowTextW(dialog, TMT_APP_NAME_W);
        SetDlgItemTextW(dialog, kIdConfirmHeading, text->heading.c_str());
        SetDlgItemTextW(dialog, kIdConfirmList, text->body.c_str());
        SetDlgItemTextW(dialog, IDOK, LoadStr(IDS_SWEEP_BTN_CONFIRM).c_str());
        SetDlgItemTextW(dialog, IDCANCEL, LoadStr(IDS_SWEEP_BTN_CANCEL).c_str());
        // Cancel is the default and has the focus: Enter never removes anything.
        SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
        SetFocus(GetDlgItem(dialog, IDCANCEL));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            EndDialog(dialog, LOWORD(wp));
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

void PushText(std::vector<WORD> &out, const wchar_t *text)
{
    for (; *text; text++)
        out.push_back(static_cast<WORD>(*text));
    out.push_back(0);
}

// One control of an in-memory dialog template (class given as a predefined atom).
void PushControl(std::vector<WORD> &out, DWORD style, short x, short y, short cx, short cy, WORD id, WORD class_atom)
{
    if (out.size() % 2)
        out.push_back(0);   // every item starts on a DWORD boundary
    style |= WS_CHILD | WS_VISIBLE;
    out.insert(out.end(), { LOWORD(style), HIWORD(style), 0, 0, static_cast<WORD>(x), static_cast<WORD>(y),
                            static_cast<WORD>(cx), static_cast<WORD>(cy), id, 0xFFFF, class_atom, 0, 0 });
}

// True when the user chose to remove. The template is built here so the texts come from the
// string table in the current language (no second copy of the layout per language).
bool ConfirmRemoval(HWND owner, const ConfirmText &text)
{
    const WORD kButton = 0x0080, kEdit = 0x0081, kStatic = 0x0082;
    const DWORD style = DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    std::vector<WORD> dialog = { LOWORD(style), HIWORD(style), 0, 0, 4 /* controls */, 0, 0, 380, 240, 0, 0 };
    PushText(dialog, L"");
    dialog.push_back(9);
    PushText(dialog, L"Segoe UI");
    PushControl(dialog, SS_LEFT | SS_NOPREFIX, 7, 7, 366, 18, kIdConfirmHeading, kStatic);
    PushControl(dialog,
                WS_BORDER | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                    ES_AUTOHSCROLL,
                7, 28, 366, 184, kIdConfirmList, kEdit);
    PushControl(dialog, WS_TABSTOP | BS_PUSHBUTTON, 199, 219, 84, 14, IDOK, kButton);
    PushControl(dialog, WS_TABSTOP | BS_DEFPUSHBUTTON, 289, 219, 84, 14, IDCANCEL, kButton);
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), reinterpret_cast<LPCDLGTEMPLATEW>(dialog.data()), owner,
                                   ConfirmProc, reinterpret_cast<LPARAM>(&text)) == IDOK;
}

// "\n" (string table) into the line ends an edit control shows.
std::wstring EditLines(const std::wstring &text)
{
    std::wstring out;
    for (wchar_t c : text) {
        if (c == L'\n')
            out += L'\r';
        out += c;
    }
    return out;
}

// Tab, arrow and accelerator keys for a top-level window that is not a dialog: the host's
// message loop is shared by every app and does not call IsDialogMessage.
HHOOK g_hook = nullptr;
HWND g_window = nullptr;

LRESULT CALLBACK KeyHook(int code, WPARAM wp, LPARAM lp)
{
    MSG *msg = reinterpret_cast<MSG *>(lp);
    if (code == HC_ACTION && wp == PM_REMOVE && g_window && msg->message >= WM_KEYFIRST && msg->message <= WM_KEYLAST &&
        (msg->hwnd == g_window || IsChild(g_window, msg->hwnd)) && IsDialogMessageW(g_window, msg)) {
        msg->message = WM_NULL;   // handled: the loop's TranslateMessage / DispatchMessage see nothing
        msg->wParam = 0;
        msg->lParam = 0;
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}

// Themed common controls (version 6) without changing the manifest every app shares: the
// activation context of the Windows shell is used while the controls are created. Returns
// false (classic look, everything still works) when it is unavailable.
bool EnterVisualStyles(ULONG_PTR *cookie)
{
    static HANDLE context = INVALID_HANDLE_VALUE;
    static bool tried = false;
    if (!tried) {
        tried = true;
        wchar_t system_dir[MAX_PATH];
        UINT n = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            ACTCTXW request = {};
            request.cbSize = sizeof(request);
            request.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID;
            request.lpSource = L"shell32.dll";
            request.lpAssemblyDirectory = system_dir;
            request.lpResourceName = MAKEINTRESOURCEW(124);
            context = CreateActCtxW(&request);
        }
    }
    return context != INVALID_HANDLE_VALUE && ActivateActCtx(context, cookie);
}

unsigned KindString(SweepItemKind kind)
{
    switch (kind) {
    case SweepItemKind::File:
        return IDS_SWEEP_KIND_FILE;
    case SweepItemKind::Shortcut:
        return IDS_SWEEP_KIND_SHORTCUT;
    case SweepItemKind::RegistryKey:
        return IDS_SWEEP_KIND_REGKEY;
    case SweepItemKind::RunEntry:
        return IDS_SWEEP_KIND_RUN;
    case SweepItemKind::AppFolder:
        return IDS_SWEEP_KIND_APPFOLDER;
    default:
        return IDS_SWEEP_KIND_FOLDER;
    }
}

std::wstring NoteText(const SweepItem &item)
{
    std::wstring text = LoadStr(KindString(item.kind));
    unsigned note = 0;
    if (item.note == SweepNote::Related)
        note = item.kind == SweepItemKind::AppFolder ? IDS_SWEEP_NOTE_CHECK : IDS_SWEEP_NOTE_RELATED;
    else if (item.note == SweepNote::SameName)
        note = IDS_SWEEP_NOTE_SAMENAME;
    else if (item.note == SweepNote::Shared)
        note = IDS_SWEEP_NOTE_SHARED;
    else if (item.note == SweepNote::Target)
        note = IDS_SWEEP_NOTE_TARGET;
    return note ? text + L" \u00B7 " + LoadStr(note) : text;
}

bool IsRegistryRow(const SweepItem &item)
{
    return item.kind == SweepItemKind::RegistryKey || item.kind == SweepItemKind::RunEntry;
}

void AddColumn(HWND list, int index, unsigned text_id, int format)
{
    std::wstring text = LoadStr(text_id);
    LVCOLUMNW column = {};
    column.mask = LVCF_TEXT | LVCF_FMT | LVCF_WIDTH | LVCF_SUBITEM;
    column.fmt = format;
    column.cx = 100;
    column.iSubItem = index;
    column.pszText = text.data();
    SendMessageW(list, LVM_INSERTCOLUMNW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(&column));
}

void SetCell(HWND list, int row, int column, const std::wstring &text)
{
    LVITEMW cell = {};
    cell.iSubItem = column;
    cell.pszText = const_cast<wchar_t *>(text.c_str());
    SendMessageW(list, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&cell));
}

std::wstring WindowText(HWND window)
{
    int length = GetWindowTextLengthW(window);
    std::wstring text(static_cast<size_t>(length > 0 ? length : 0), L'\0');
    if (length > 0)
        GetWindowTextW(window, text.data(), length + 1);
    return text;
}

} // namespace

int SweepWindow::Scale(int value) const
{
    return MulDiv(value, static_cast<int>(hwnd_ ? GetDpiForWindow(hwnd_) : 96), 96);
}

bool SweepWindow::Show()
{
    if (hwnd_) {
        if (IsIconic(hwnd_))
            ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        return true;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
        wc.lpszClassName = kClass;
        if (!RegisterClassW(&wc))
            return false;
        registered = true;
    }
    HWND created = CreateWindowExW(WS_EX_CONTROLPARENT, kClass, TMT_APP_NAME_W, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                   CW_USEDEFAULT, CW_USEDEFAULT, 1000, 640, nullptr, nullptr, GetModuleHandleW(nullptr),
                                   this);
    if (!created)
        return false;
    SetWindowPos(hwnd_, nullptr, 0, 0, Scale(1000), Scale(640), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CreateControls();
    ApplyFont();
    Layout();
    DragAcceptFiles(hwnd_, TRUE);
    g_window = hwnd_;
    if (!g_hook)
        g_hook = SetWindowsHookExW(WH_GETMESSAGE, KeyHook, nullptr, GetCurrentThreadId());
    ReloadApps();
    UpdateState();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(search_);
    return true;
}

void SweepWindow::Destroy()
{
    if (hwnd_)
        DestroyWindow(hwnd_);
}

void SweepWindow::CreateControls()
{
    ULONG_PTR cookie = 0;
    bool themed = EnterVisualStyles(&cookie);
    INITCOMMONCONTROLSEX init = { sizeof(init), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&init);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    auto make = [&](const wchar_t *window_class, const std::wstring &text, DWORD style, DWORD ex_style, int id) {
        return CreateWindowExW(ex_style, window_class, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    };
    const DWORD list_style = WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS;
    search_ = make(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, kIdSearch);
    apps_list_ = make(WC_LISTVIEWW, L"", list_style, WS_EX_CLIENTEDGE, kIdApps);
    choose_ = make(L"BUTTON", LoadStr(IDS_SWEEP_MENU_CHOOSE), WS_TABSTOP | BS_PUSHBUTTON, 0, kIdChoose);
    refresh_ = make(L"BUTTON", LoadStr(IDS_SWEEP_BTN_REFRESH), WS_TABSTOP | BS_PUSHBUTTON, 0, kIdRefresh);
    summary_ = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, -1);
    hint_ = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, -1);
    items_list_ = make(WC_LISTVIEWW, L"", list_style, WS_EX_CLIENTEDGE, kIdItems);
    select_all_ = make(L"BUTTON", LoadStr(IDS_SWEEP_SELECT_ALL), WS_TABSTOP | BS_AUTOCHECKBOX, 0, kIdSelectAll);
    total_ = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, -1);
    uninstall_ = make(L"BUTTON", LoadStr(IDS_SWEEP_BTN_UNINSTALL), WS_TABSTOP | BS_PUSHBUTTON, 0, kIdUninstall);
    remove_ = make(L"BUTTON", LoadStr(IDS_SWEEP_BTN_REMOVE), WS_TABSTOP | BS_PUSHBUTTON, 0, kIdRemove);
    if (themed)
        DeactivateActCtx(0, cookie);

    std::wstring cue = LoadStr(IDS_SWEEP_SEARCH);
    SendMessageW(search_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));   // themed controls only
    SendMessageW(apps_list_, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(items_list_, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                 LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_CHECKBOXES | LVS_EX_LABELTIP);
    SetWindowTheme(apps_list_, L"Explorer", nullptr);
    SetWindowTheme(items_list_, L"Explorer", nullptr);
    AddColumn(apps_list_, 0, IDS_SWEEP_COL_NAME, LVCFMT_LEFT);
    AddColumn(apps_list_, 1, IDS_SWEEP_COL_PUBLISHER, LVCFMT_LEFT);
    AddColumn(apps_list_, 2, IDS_SWEEP_COL_VERSION, LVCFMT_LEFT);
    AddColumn(apps_list_, 3, IDS_SWEEP_COL_SIZE, LVCFMT_RIGHT);
    AddColumn(items_list_, 0, IDS_SWEEP_COL_ITEM, LVCFMT_LEFT);
    AddColumn(items_list_, 1, IDS_SWEEP_COL_KIND, LVCFMT_LEFT);
    AddColumn(items_list_, 2, IDS_SWEEP_COL_SIZE, LVCFMT_RIGHT);
}

void SweepWindow::ApplyFont()
{
    NONCLIENTMETRICSW metrics = {};
    metrics.cbSize = sizeof(metrics);
    HFONT font = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(hwnd_)))
        font = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!font)
        return;
    const HWND controls[] = { search_, apps_list_, choose_, refresh_, summary_, hint_, items_list_,
                              select_all_, total_, uninstall_, remove_ };
    for (HWND control : controls)
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (font_)
        DeleteObject(font_);
    font_ = font;
}

void SweepWindow::Layout()
{
    RECT client;
    GetClientRect(hwnd_, &client);
    const int margin = Scale(12), gap = Scale(8), row = Scale(28), nudge = Scale(5);
    int left_w = (client.right - 3 * margin) * 46 / 100;
    if (left_w < Scale(280))
        left_w = Scale(280);
    const int right_x = margin + left_w + margin;
    const int right_w = client.right - right_x - margin > Scale(200) ? client.right - right_x - margin : Scale(200);
    const int buttons_y = client.bottom - margin - row;
    auto place = [](HWND control, int x, int y, int w, int h) {
        SetWindowPos(control, nullptr, x, y, w > 0 ? w : 0, h > 0 ? h : 0, SWP_NOZORDER | SWP_NOACTIVATE);
    };

    const int list_y = margin + row + gap;
    place(search_, margin, margin, left_w, row);
    place(apps_list_, margin, list_y, left_w, buttons_y - gap - list_y);
    const int choose_w = Scale(140), refresh_w = Scale(100);
    place(choose_, margin, buttons_y, choose_w, row);
    place(refresh_, margin + choose_w + gap, buttons_y, refresh_w, row);
    place(summary_, margin + choose_w + refresh_w + 2 * gap, buttons_y + nudge,
          left_w - choose_w - refresh_w - 2 * gap, row - nudge);

    const int hint_h = Scale(56);
    const int select_y = buttons_y - gap - row;
    const int items_y = margin + hint_h + gap;
    place(hint_, right_x, margin, right_w, hint_h);
    place(items_list_, right_x, items_y, right_w, select_y - gap - items_y);
    const int select_w = Scale(170);
    place(select_all_, right_x, select_y, select_w, row);
    place(total_, right_x + select_w + gap, select_y + nudge, right_w - select_w - gap, row - nudge);
    const int remove_w = Scale(210), uninstall_w = Scale(140);
    place(remove_, right_x + right_w - remove_w, buttons_y, remove_w, row);
    place(uninstall_, right_x + right_w - remove_w - gap - uninstall_w, buttons_y, uninstall_w, row);

    const int bar = GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(hwnd_)) + Scale(6);
    const int apps_w = left_w - bar, items_w = right_w - bar;
    ListView_SetColumnWidth(apps_list_, 0, apps_w * 44 / 100);
    ListView_SetColumnWidth(apps_list_, 1, apps_w * 26 / 100);
    ListView_SetColumnWidth(apps_list_, 2, apps_w * 15 / 100);
    ListView_SetColumnWidth(apps_list_, 3, apps_w * 15 / 100);
    ListView_SetColumnWidth(items_list_, 0, items_w * 56 / 100);
    ListView_SetColumnWidth(items_list_, 1, items_w * 28 / 100);
    ListView_SetColumnWidth(items_list_, 2, items_w * 16 / 100);
}

// Reads the installed programs again (registry only) and asks for their icons. Icons are read
// off the UI thread: the paths come from the registry and reading one can take long.
void SweepWindow::ReloadApps()
{
    apps_ = SweepListInstalled();
    app_icons_.assign(apps_.size(), 0);
    const unsigned generation = ++icon_generation_;   // icons still on their way are for the old list
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(hwnd_));
    HIMAGELIST icons = ImageList_Create(size, size, ILC_COLOR32 | ILC_MASK, 64, 64);
    if (icons) {
        ImageList_AddIcon(icons, LoadIconW(nullptr, IDI_APPLICATION));   // index 0: no icon of its own
        // The list owns the image list it holds; the one it held before is ours to free.
        HIMAGELIST old = ListView_SetImageList(apps_list_, icons, LVSIL_SMALL);
        if (old)
            ImageList_Destroy(old);
        std::vector<IconRequest> requests;
        for (size_t i = 0; i < apps_.size(); i++) {
            if (!apps_[i].listed || apps_[i].icon_path.empty())
                continue;
            IconRequest request;
            request.app = i;
            request.path = apps_[i].icon_path;
            request.index = apps_[i].icon_index;
            requests.push_back(std::move(request));
        }
        HWND target = hwnd_;
        std::thread([target, generation, requests]() {
            IconResult *result = new IconResult();
            result->generation = generation;
            for (const IconRequest &request : requests) {
                HICON icon = SweepLoadIcon(request.path, request.index);
                if (icon)
                    result->icons.emplace_back(request.app, icon);
            }
            if (!PostMessageW(target, kMsgIconsDone, 0, reinterpret_cast<LPARAM>(result)))
                DestroyIcons(result);
        }).detach();
    }
    FillApps();
}

// Icons read by the worker: shown when they are for the current list, dropped otherwise.
void SweepWindow::OnIconsLoaded(LPARAM lp)
{
    IconResult *result = reinterpret_cast<IconResult *>(lp);
    if (!result)
        return;
    HIMAGELIST icons = result->generation == icon_generation_ && apps_list_
                           ? ListView_GetImageList(apps_list_, LVSIL_SMALL)
                           : nullptr;
    if (icons) {
        for (const auto &entry : result->icons) {
            if (entry.first >= app_icons_.size())
                continue;
            int index = ImageList_AddIcon(icons, entry.second);
            if (index > 0)
                app_icons_[entry.first] = index;
        }
        const int rows = ListView_GetItemCount(apps_list_);
        for (int row = 0; row < rows; row++) {
            LVITEMW item = {};
            item.mask = LVIF_PARAM;
            item.iItem = row;
            if (!SendMessageW(apps_list_, LVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item)))
                continue;
            size_t app = static_cast<size_t>(item.lParam);
            if (app >= app_icons_.size() || app_icons_[app] == 0)
                continue;
            item.mask = LVIF_IMAGE;
            item.iImage = app_icons_[app];
            SendMessageW(apps_list_, LVM_SETITEMW, 0, reinterpret_cast<LPARAM>(&item));
        }
    }
    DestroyIcons(result);
}

// After Refresh: the selected program as it is registered now.
void SweepWindow::SyncCurrent()
{
    if (!has_current_ || current_.id.empty())
        return;   // a picked file has no registration to follow
    for (const SweepApp &app : apps_) {
        if (app.id == current_.id) {
            current_ = app;
            return;
        }
    }
    current_.installed = false;   // uninstalled somewhere else
    current_.listed = false;
}

// Shows the listed programs that match the search box, keeping the current one selected.
void SweepWindow::FillApps()
{
    std::wstring needle = WindowText(search_);
    filling_ = true;
    SendMessageW(apps_list_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(apps_list_);
    int row = 0, selected = -1;
    unsigned long long total = 0;
    for (size_t i = 0; i < apps_.size(); i++) {
        const SweepApp &app = apps_[i];
        if (!app.listed)
            continue;
        if (!needle.empty() && !StrStrIW(app.name.c_str(), needle.c_str()) &&
            !StrStrIW(app.publisher.c_str(), needle.c_str()))
            continue;
        LVITEMW item = {};
        item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        item.iItem = row;
        item.pszText = const_cast<wchar_t *>(app.name.c_str());
        item.iImage = app_icons_[i];
        item.lParam = static_cast<LPARAM>(i);
        SendMessageW(apps_list_, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item));
        SetCell(apps_list_, row, 1, app.publisher);
        SetCell(apps_list_, row, 2, app.version);
        SetCell(apps_list_, row, 3, app.size_bytes ? SweepFormatSize(app.size_bytes) : std::wstring());
        if (has_current_ && !current_.id.empty() && app.id == current_.id)
            selected = row;
        total += app.size_bytes;
        row++;
    }
    if (selected >= 0) {
        ListView_SetItemState(apps_list_, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(apps_list_, selected, FALSE);
    }
    SendMessageW(apps_list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(apps_list_, nullptr, TRUE);
    filling_ = false;
    SetWindowTextW(summary_, Fmt(IDS_SWEEP_SUMMARY, { std::to_wstring(row), SweepFormatSize(total) }).c_str());
}

void SweepWindow::SelectApp(const SweepApp &app)
{
    current_ = app;
    has_current_ = true;
    pending_uninstall_ = false;
    uninstaller_exited_ = false;
    just_uninstalled_ = false;
    StartScan();
}

// An executable or a shortcut, picked or dropped: the installed program it belongs to, else
// the file as a portable app.
void SweepWindow::OpenPath(const std::wstring &path)
{
    std::wstring exe = path;
    if (PathMatchSpecW(path.c_str(), L"*.lnk"))
        exe = SweepResolveShortcut(path);
    DWORD attributes = exe.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(exe.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        !PathMatchSpecW(exe.c_str(), L"*.exe")) {
        MessageBoxW(hwnd_, LoadStr(IDS_SWEEP_ERROR_NOT_APP).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::string exe8 = WideToUtf8(exe);
    const SweepApp *owner = nullptr;
    for (const SweepApp &app : apps_) {
        bool inside = !app.install_dir.empty() &&
                      sweep_win_app_folder_is_removable(WideToUtf8(app.install_dir).c_str()) == 1 &&
                      sweep_win_path_is_under(exe8.c_str(), WideToUtf8(app.install_dir).c_str()) == 1;
        bool is_icon = lstrcmpiW(app.icon_path.c_str(), exe.c_str()) == 0;
        if ((inside || is_icon) && (!owner || app.install_dir.size() > owner->install_dir.size()))
            owner = &app;
    }
    SweepApp picked = owner ? *owner : SweepAppFromExe(exe);
    if (picked.is_protected || (picked.installed && !picked.listed)) {
        MessageBoxW(hwnd_, Fmt(IDS_SWEEP_PROTECTED, { picked.name }).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
        return;
    }
    SelectApp(picked);
    SetWindowTextW(search_, L"");   // show every program again, so an installed one's row can be selected
    FillApps();
}

void SweepWindow::StartScan()
{
    ++generation_;
    scanning_ = true;
    items_.clear();
    FillItems();
    UpdateState();
    // Sizes mean walking folders: off the UI thread. The result comes back as a message; a
    // newer scan (generation) makes an older result stale.
    HWND target = hwnd_;
    unsigned generation = generation_;
    SweepApp app = current_;
    std::vector<SweepApp> all = apps_;
    std::thread([target, generation, app, all]() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        ScanResult *result = new ScanResult();
        result->generation = generation;
        result->items = SweepScanLeftovers(app, all);
        if (SUCCEEDED(hr))
            CoUninitialize();
        if (!PostMessageW(target, kMsgScanDone, 0, reinterpret_cast<LPARAM>(result)))
            delete result;
    }).detach();
}

void SweepWindow::FillItems()
{
    filling_ = true;
    SendMessageW(items_list_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(items_list_);
    for (size_t i = 0; i < items_.size(); i++) {
        const SweepItem &source = items_[i];
        int row = static_cast<int>(i);
        LVITEMW item = {};
        item.mask = LVIF_TEXT;
        item.iItem = row;
        item.pszText = const_cast<wchar_t *>(source.display.c_str());
        SendMessageW(items_list_, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item));
        SetCell(items_list_, row, 1, NoteText(source));
        SetCell(items_list_, row, 2, IsRegistryRow(source) ? std::wstring() : SweepFormatSize(source.bytes));
        ListView_SetCheckState(items_list_, row, source.checked ? TRUE : FALSE);
    }
    SendMessageW(items_list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(items_list_, nullptr, TRUE);
    filling_ = false;
}

// The hint, the total, and which buttons can be used, from the current state.
void SweepWindow::UpdateState()
{
    unsigned long long bytes = 0;
    size_t checked = 0, selectable = 0, selected_of_all = 0;
    for (const SweepItem &item : items_) {
        if (item.checked) {
            checked++;
            bytes += item.bytes;
        }
        if (item.in_select_all) {
            selectable++;
            selected_of_all += item.checked ? 1 : 0;
        }
    }
    std::wstring total;
    if (!items_.empty())
        total = Fmt(IDS_SWEEP_TOTAL, { std::to_wstring(checked), SweepFormatSize(bytes) });
    SetWindowTextW(total_, total.c_str());
    SendMessageW(select_all_, BM_SETCHECK, selectable > 0 && selected_of_all == selectable ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(select_all_, selectable > 0);
    EnableWindow(remove_, checked > 0 && !scanning_ && !removing_);
    EnableWindow(uninstall_, has_current_ && current_.installed && !pending_uninstall_ && !removing_);

    std::wstring hint;
    if (removing_)
        hint = LoadStr(IDS_SWEEP_WORKING);
    else if (!has_current_)
        hint = LoadStr(IDS_SWEEP_HINT_PICK);
    else if (pending_uninstall_)
        hint = Fmt(uninstaller_exited_ ? IDS_SWEEP_UNINSTALL_STILL : IDS_SWEEP_UNINSTALL_RUNNING, { current_.name });
    else if (scanning_)
        hint = Fmt(IDS_SWEEP_HINT_SCANNING, { current_.name });
    else if (current_.installed)
        hint = Fmt(items_.empty() ? IDS_SWEEP_HINT_INSTALLED_NONE : IDS_SWEEP_HINT_INSTALLED, { current_.name });
    else if (items_.empty())
        hint = Fmt(just_uninstalled_ ? IDS_SWEEP_UNINSTALL_CLEAN : IDS_SWEEP_NONE, { current_.name });
    else if (!current_.exe_path.empty())
        hint = Fmt(IDS_SWEEP_HINT_PICKED, { current_.name });   // a picked file: nothing is ticked for it
    else
        hint = Fmt(just_uninstalled_ ? IDS_SWEEP_UNINSTALL_GONE : IDS_SWEEP_HINT_LEFTOVERS, { current_.name });
    SetWindowTextW(hint_, hint.c_str());
}

// After an uninstaller was started: is the program still registered?
void SweepWindow::Recheck()
{
    if (!pending_uninstall_ || !has_current_)
        return;
    // One registry open: this runs every time the window comes to the front.
    if (SweepIsRegistered(current_)) {
        UpdateState();
        return;
    }
    ReloadApps();
    pending_uninstall_ = false;
    just_uninstalled_ = true;
    current_.installed = false;
    current_.listed = false;
    StartScan();
}

void SweepWindow::OnAppsNotify(NMHDR *header)
{
    if (header->code != LVN_ITEMCHANGED || filling_)
        return;
    NMLISTVIEW *change = reinterpret_cast<NMLISTVIEW *>(header);
    if (!(change->uChanged & LVIF_STATE) || !(change->uNewState & LVIS_SELECTED) || (change->uOldState & LVIS_SELECTED))
        return;
    size_t index = static_cast<size_t>(change->lParam);
    if (index < apps_.size())
        SelectApp(apps_[index]);
}

void SweepWindow::OnItemsNotify(NMHDR *header)
{
    if (header->code == NM_DBLCLK) {
        // Double-click: show the file in File Explorer, to check what it is before ticking it.
        NMITEMACTIVATE *activate = reinterpret_cast<NMITEMACTIVATE *>(header);
        if (activate->iItem >= 0 && static_cast<size_t>(activate->iItem) < items_.size() &&
            !IsRegistryRow(items_[static_cast<size_t>(activate->iItem)]))
            SweepReveal(items_[static_cast<size_t>(activate->iItem)].path);
        return;
    }
    if (header->code != LVN_ITEMCHANGED || filling_)
        return;
    NMLISTVIEW *change = reinterpret_cast<NMLISTVIEW *>(header);
    if (!(change->uChanged & LVIF_STATE) || change->iItem < 0 || static_cast<size_t>(change->iItem) >= items_.size())
        return;
    if (((change->uNewState ^ change->uOldState) & LVIS_STATEIMAGEMASK) == 0)
        return;
    items_[static_cast<size_t>(change->iItem)].checked = ListView_GetCheckState(items_list_, change->iItem) != 0;
    UpdateState();
}

void SweepWindow::OnSelectAll()
{
    bool tick = SendMessageW(select_all_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    filling_ = true;
    for (size_t i = 0; i < items_.size(); i++) {
        if (!items_[i].in_select_all && tick)
            continue;   // a folder that may hold more than this program is ticked by hand only
        items_[i].checked = tick;
        ListView_SetCheckState(items_list_, static_cast<int>(i), tick ? TRUE : FALSE);
    }
    filling_ = false;
    UpdateState();
}

// Starts the program's own uninstaller after a confirmation, then waits for it to exit.
void SweepWindow::OnUninstall()
{
    if (!has_current_ || !current_.installed || pending_uninstall_ || removing_)
        return;
    auto problem = [this](SweepLaunch launch) {
        if (launch == SweepLaunch::NoCommand || launch == SweepLaunch::Refused) {
            // Nothing Sweep may start: Windows Settings can still remove the program.
            if (MessageBoxW(hwnd_, Fmt(IDS_SWEEP_UNINSTALL_NO_COMMAND, { current_.name, TMT_APP_NAME_W }).c_str(),
                            TMT_APP_NAME_W, MB_YESNO | MB_ICONINFORMATION) == IDYES)
                ShellExecuteW(hwnd_, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
        } else if (launch != SweepLaunch::Cancelled) {
            MessageBoxW(hwnd_, Fmt(IDS_SWEEP_UNINSTALL_FAILED, { current_.name }).c_str(), TMT_APP_NAME_W,
                        MB_OK | MB_ICONERROR);
        }
    };
    // Resolved first: the question shows the exact command line that is started, or is not asked.
    SweepUninstallPlan plan;
    SweepLaunch resolved = SweepResolveUninstaller(current_, plan);
    if (resolved != SweepLaunch::Started) {
        problem(resolved);
        return;
    }
    std::wstring question = Fmt(IDS_SWEEP_UNINSTALL_CONFIRM, { current_.name, plan.command_line, TMT_APP_NAME_W });
    if (MessageBoxW(hwnd_, question.c_str(), TMT_APP_NAME_W, MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK)
        return;
    HANDLE process = nullptr;
    SweepLaunch launched = SweepStartUninstaller(hwnd_, current_, plan, &process);
    if (launched != SweepLaunch::Started) {
        problem(launched);
        return;
    }
    pending_uninstall_ = true;
    uninstaller_exited_ = process == nullptr;
    unsigned serial = ++uninstall_serial_;
    if (process) {
        // Only its exit is awaited; nothing it prints or returns is read.
        HWND target = hwnd_;
        std::thread([target, process, serial]() {
            WaitForSingleObject(process, INFINITE);
            CloseHandle(process);
            PostMessageW(target, kMsgUninstallExited, serial, 0);
        }).detach();
    }
    UpdateState();
}

// Moves the ticked rows to the Recycle Bin (registry rows: saved to a file, then deleted)
// after a confirmation that names every one of them. The work runs on a worker thread while
// this window is disabled.
void SweepWindow::OnRemove()
{
    std::vector<SweepItem> chosen;
    std::vector<std::wstring> files, registry;
    for (const SweepItem &item : items_) {
        if (!item.checked)
            continue;
        chosen.push_back(item);
        (IsRegistryRow(item) ? registry : files).push_back(item.display);
    }
    if (chosen.empty() || scanning_ || removing_)
        return;
    // Asked before the question and again after it: the program may have been started,
    // installed again or uninstalled, or another one installed into a ticked folder.
    auto still_valid = [&](std::vector<SweepApp> &installed) {
        if (SweepIsRunning(current_, chosen)) {
            MessageBoxW(hwnd_, Fmt(IDS_SWEEP_RUNNING, { current_.name }).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
            return false;
        }
        installed = SweepListInstalled();
        if (SweepStateChanged(current_, chosen, installed)) {
            MessageBoxW(hwnd_, Fmt(IDS_SWEEP_CHANGED, { current_.name }).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONWARNING);
            return false;
        }
        return true;
    };
    std::vector<SweepApp> installed;
    if (!still_valid(installed))
        return;
    std::wstring backup = registry.empty() ? std::wstring() : SweepBackupPath(current_, LoadStr(IDS_SWEEP_BACKUP_NAME));
    ConfirmText text;
    text.heading = Fmt(IDS_SWEEP_CONFIRM, { std::to_wstring(chosen.size()), current_.name });
    if (!files.empty())
        text.body += Fmt(IDS_SWEEP_CONFIRM_FILES, { AllLines(files) });
    if (!registry.empty())
        text.body += (text.body.empty() ? L"" : L"\n") + Fmt(IDS_SWEEP_CONFIRM_REGISTRY, { backup, AllLines(registry) });
    text.body = EditLines(text.body);
    if (!ConfirmRemoval(hwnd_, text) || !hwnd_)
        return;
    if (!still_valid(installed))
        return;

    removing_ = true;
    EnableWindow(hwnd_, FALSE);   // nothing else can be started while rows are being removed
    UpdateState();
    UpdateWindow(hwnd_);
    HWND target = hwnd_;
    SweepApp app = current_;
    std::thread([target, app, chosen, backup, installed]() {
        // The shell's file operation wants COM, and may show Windows' own question (owned by
        // the disabled window) before it deletes what the Recycle Bin cannot hold.
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SweepRemoveResult *result = new SweepRemoveResult(SweepRemove(target, app, chosen, backup, installed));
        if (SUCCEEDED(hr))
            CoUninitialize();
        if (!PostMessageW(target, kMsgRemoveDone, 0, reinterpret_cast<LPARAM>(result)))
            delete result;
    }).detach();
}

void SweepWindow::OnRemoved(LPARAM lp)
{
    SweepRemoveResult *done = reinterpret_cast<SweepRemoveResult *>(lp);
    if (!done)
        return;
    SweepRemoveResult result = std::move(*done);
    delete done;
    removing_ = false;
    EnableWindow(hwnd_, TRUE);
    SetForegroundWindow(hwnd_);
    UpdateState();

    std::wstring report = Fmt(IDS_SWEEP_DONE, { std::to_wstring(result.removed) });
    if (!result.backup.empty())
        report += L"\n\n" + Fmt(IDS_SWEEP_RESULT_BACKUP, { result.backup });
    if (result.backup_failed)
        report += L"\n\n" + LoadStr(IDS_SWEEP_RESULT_BACKUP_FAILED);
    if (!result.failed.empty())
        report += L"\n\n" + Fmt(IDS_SWEEP_RESULT_FAILED, { Lines(result.failed) });
    if (!result.skipped.empty())
        report += L"\n\n" + Fmt(IDS_SWEEP_RESULT_SKIPPED, { Lines(result.skipped) });
    bool clean = result.failed.empty() && result.skipped.empty() && !result.backup_failed;
    MessageBoxW(hwnd_, report.c_str(), TMT_APP_NAME_W, MB_OK | (clean ? MB_ICONINFORMATION : MB_ICONWARNING));
    if (hwnd_)
        StartScan();
}

void SweepWindow::ChooseApp()
{
    if (!Show() || removing_)
        return;
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        MessageBoxW(hwnd_, LoadStr(IDS_SWEEP_ERROR_DIALOG).c_str(), TMT_APP_NAME_W, MB_OK | MB_ICONERROR);
        return;
    }
    std::wstring picked;
    std::wstring filter_name = LoadStr(IDS_SWEEP_FILTER_EXE);
    COMDLG_FILTERSPEC filter = { filter_name.c_str(), L"*.exe;*.lnk" };
    DWORD options = 0;
    dialog->GetOptions(&options);
    // FOS_NODEREFERENCELINKS: a shortcut comes back as itself and is resolved by OpenPath.
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NODEREFERENCELINKS);
    dialog->SetFileTypes(1, &filter);
    dialog->SetTitle(LoadStr(IDS_SWEEP_PICK_TITLE).c_str());
    if (SUCCEEDED(dialog->Show(hwnd_))) {
        IShellItem *item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path)
                picked = path;
            CoTaskMemFree(path);
            item->Release();
        }
    }
    dialog->Release();
    if (!picked.empty() && hwnd_)
        OpenPath(picked);
}

LRESULT CALLBACK SweepWindow::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto *created = static_cast<SweepWindow *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        created->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    }
    auto *self = reinterpret_cast<SweepWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self && self->hwnd_ ? self->Handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT SweepWindow::Handle(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        if (search_ && wp != SIZE_MINIMIZED)
            Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = reinterpret_cast<MINMAXINFO *>(lp);
        info->ptMinTrackSize.x = Scale(760);
        info->ptMinTrackSize.y = Scale(420);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *suggested = reinterpret_cast<const RECT *>(lp);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (search_) {
            ApplyFont();
            Layout();
        }
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case kIdSearch:
            if (HIWORD(wp) == EN_CHANGE && search_)
                FillApps();
            break;
        case kIdChoose:
            ChooseApp();
            break;
        case kIdRefresh:
            if (pending_uninstall_) {
                Recheck();
            } else {
                ReloadApps();
                SyncCurrent();
                if (has_current_)
                    StartScan();
            }
            break;
        case kIdSelectAll:
            OnSelectAll();
            break;
        case kIdUninstall:
            OnUninstall();
            break;
        case kIdRemove:
            OnRemove();
            break;
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR *header = reinterpret_cast<NMHDR *>(lp);
        if (header->idFrom == kIdApps)
            OnAppsNotify(header);
        else if (header->idFrom == kIdItems)
            OnItemsNotify(header);
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        wchar_t path[MAX_PATH * 2];
        UINT length = DragQueryFileW(drop, 0, path, MAX_PATH * 2);
        DragFinish(drop);
        if (length > 0 && !removing_) {
            SetForegroundWindow(hwnd_);
            OpenPath(std::wstring(path, length));
        }
        return 0;
    }
    case WM_ACTIVATE:
        // Many uninstallers hand over to a copy of themselves and exit at once: coming back
        // to this window is the moment to look again.
        if (LOWORD(wp) != WA_INACTIVE && pending_uninstall_)
            PostMessageW(hwnd_, kMsgRecheck, 0, 0);
        break;
    case kMsgRecheck:
        Recheck();
        return 0;
    case kMsgUninstallExited:
        if (static_cast<unsigned>(wp) == uninstall_serial_ && pending_uninstall_) {
            uninstaller_exited_ = true;
            Recheck();
        }
        return 0;
    case kMsgIconsDone:
        OnIconsLoaded(lp);
        return 0;
    case kMsgRemoveDone:
        OnRemoved(lp);
        return 0;
    case kMsgScanDone: {
        ScanResult *result = reinterpret_cast<ScanResult *>(lp);
        if (result && result->generation == generation_) {
            items_ = std::move(result->items);
            scanning_ = false;
            FillItems();
            UpdateState();
        }
        delete result;
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY: {
        if (g_hook) {
            UnhookWindowsHookEx(g_hook);
            g_hook = nullptr;
        }
        g_window = nullptr;
        if (font_)
            DeleteObject(font_);
        font_ = nullptr;
        ++generation_;   // a scan still running reports to a window that is gone
        ++icon_generation_;
        search_ = apps_list_ = choose_ = refresh_ = summary_ = hint_ = items_list_ = nullptr;
        select_all_ = total_ = uninstall_ = remove_ = nullptr;
        items_.clear();
        has_current_ = scanning_ = pending_uninstall_ = just_uninstalled_ = removing_ = false;
        HWND closing = hwnd_;
        hwnd_ = nullptr;
        return DefWindowProcW(closing, msg, wp, lp);
    }
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace tmt
