// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermController.h"

#include "Settings.h"
#include "Strings.h"
#include "TermDialogs.h"
#include "TermSftpWindow.h"
#include "resource.h"

#include <windows.h>

#include <algorithm>

namespace tmt {
namespace {

// Posted by the serial watcher thread; the callback only signals, the UI thread does the work.
constexpr UINT WM_SERIAL_PORTS_CHANGED = WM_APP + 41;

DWORD ReadDword(HKEY key, const wchar_t *name, DWORD fallback)
{
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return fallback;
    return value;
}

void WriteDword(HKEY key, const wchar_t *name, DWORD value)
{
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
}

void AddItems(HWND dlg, int control, unsigned int first_id, int count, int selected)
{
    for (int i = 0; i < count; i++)
        SendDlgItemMessageW(dlg, control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(LoadStr(first_id + i).c_str()));
    SendDlgItemMessageW(dlg, control, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
}

void AddNumbers(HWND dlg, int control, int first, int count, int selected)
{
    for (int i = 0; i < count; i++)
        SendDlgItemMessageW(dlg, control, CB_ADDSTRING, 0,
                            reinterpret_cast<LPARAM>(std::to_wstring(first + i).c_str()));
    SendDlgItemMessageW(dlg, control, CB_SETCURSEL, static_cast<WPARAM>(selected - first), 0);
}

int Sel(HWND dlg, int control)
{
    return static_cast<int>(SendDlgItemMessageW(dlg, control, CB_GETCURSEL, 0, 0));
}

// Every caption is set here: the dialog template carries no text, so both languages come
// from the string table.
INT_PTR CALLBACK SerialDlgProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        const TermSerialOptions &o = *reinterpret_cast<TermSerialOptions *>(lp);
        SetWindowTextW(dlg, LoadStr(IDS_TERM_DLG_TITLE).c_str());
        for (int i = 0; i < 6; i++)
            SetDlgItemTextW(dlg, IDC_TERM_LBL_BASE + i, LoadStr(IDS_TERM_DLG_BAUD + i).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_ECHO, LoadStr(IDS_TERM_DLG_ECHO).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_DTR, LoadStr(IDS_TERM_DLG_DTR).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_RTS, LoadStr(IDS_TERM_DLG_RTS).c_str());
        SetDlgItemTextW(dlg, IDOK, LoadStr(IDS_TERM_DLG_OK).c_str());
        SetDlgItemTextW(dlg, IDCANCEL, LoadStr(IDS_TERM_DLG_CANCEL).c_str());
        for (size_t i = 0; i < TERM_BAUD_PRESET_COUNT; i++)
            SendDlgItemMessageW(dlg, IDC_TERM_BAUD, CB_ADDSTRING, 0,
                                reinterpret_cast<LPARAM>(std::to_wstring(term_baud_preset(i)).c_str()));
        SetDlgItemInt(dlg, IDC_TERM_BAUD, static_cast<UINT>(o.config.baud), FALSE);
        AddNumbers(dlg, IDC_TERM_DATA, 5, 4, o.config.data_bits);
        AddItems(dlg, IDC_TERM_PARITY, IDS_TERM_PARITY_NONE, 3, o.config.parity);
        AddNumbers(dlg, IDC_TERM_STOP, 1, 2, o.config.stop_bits);
        AddItems(dlg, IDC_TERM_FLOW, IDS_TERM_FLOW_NONE, 3, o.config.flow);
        AddItems(dlg, IDC_TERM_EOL, IDS_TERM_EOL_CR, 3, o.eol);
        CheckDlgButton(dlg, IDC_TERM_ECHO, o.echo ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_TERM_DTR, o.dtr ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_TERM_RTS, o.rts ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        TermSerialOptions *o = reinterpret_cast<TermSerialOptions *>(GetWindowLongPtrW(dlg, DWLP_USER));
        TermSerialOptions next = *o;
        BOOL ok = FALSE;
        next.config.baud = GetDlgItemInt(dlg, IDC_TERM_BAUD, &ok, FALSE);
        next.config.data_bits = 5 + Sel(dlg, IDC_TERM_DATA);
        next.config.parity = static_cast<TermParity>(Sel(dlg, IDC_TERM_PARITY));
        next.config.stop_bits = 1 + Sel(dlg, IDC_TERM_STOP);
        next.config.flow = static_cast<TermFlow>(Sel(dlg, IDC_TERM_FLOW));
        next.eol = Sel(dlg, IDC_TERM_EOL);
        next.echo = IsDlgButtonChecked(dlg, IDC_TERM_ECHO) == BST_CHECKED;
        next.dtr = IsDlgButtonChecked(dlg, IDC_TERM_DTR) == BST_CHECKED;
        next.rts = IsDlgButtonChecked(dlg, IDC_TERM_RTS) == BST_CHECKED;
        if (!ok || !term_config_valid(&next.config)) {
            MessageBeep(MB_ICONWARNING);
            return TRUE;
        }
        *o = next;
        EndDialog(dlg, IDOK);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL) {
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

} // namespace

bool TermController::Create(ModuleHost *, HWND)
{
    LoadSettings();
    hosts_ok_ = hosts_.Load();
    WNDCLASSW wc = {};
    wc.lpfnWndProc = MsgProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TmtTermMessages";
    RegisterClassW(&wc);
    msg_ = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
    RefreshPorts();
    watch_ = term_serial_watch_start(OnPortsChanged, this);
    return msg_ != nullptr;
}

void TermController::Shutdown()
{
    term_serial_watch_stop(watch_);   // joins the watcher thread: no post can follow
    watch_ = nullptr;
    TermWindow::CloseAll();
    TermSftpWindow::CloseAll();
    if (msg_)
        DestroyWindow(msg_);
    msg_ = nullptr;
}

bool TermController::Tooltip(wchar_t *out, size_t capacity)
{
    if (capacity > 0)
        out[0] = L'\0';
    return true;
}

LRESULT CALLBACK TermController::MsgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
    if (msg == WM_SERIAL_PORTS_CHANGED) {
        if (auto *self = reinterpret_cast<TermController *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)))
            self->RefreshPorts();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void TermController::OnPortsChanged(void *ctx)
{
    PostMessageW(static_cast<TermController *>(ctx)->msg_, WM_SERIAL_PORTS_CHANGED, 0, 0);
}

void TermController::RefreshPorts()
{
    port_count_ = std::max(0, term_serial_list(ports_, kMaxPorts));
}

std::vector<MenuEntry> TermController::MenuEntries()
{
    std::vector<MenuEntry> ports;
    for (int i = 0; i < port_count_; i++)
        ports.push_back(MenuEntry::MakeItem(IDM_TERM_SERIAL_BASE + i, Utf8ToWide(ports_[i].name)));
    if (ports.empty())
        ports.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_TERM_MENU_NO_PORTS), false, true));
    ports.push_back(MenuEntry::MakeSeparator());
    ports.push_back(MenuEntry::MakeItem(IDM_TERM_REFRESH, LoadStr(IDS_TERM_MENU_REFRESH)));
    ports.push_back(MenuEntry::MakeItem(IDM_TERM_SETTINGS, LoadStr(IDS_TERM_MENU_SETTINGS)));
    std::vector<MenuEntry> shells = {
        MenuEntry::MakeItem(IDM_TERM_SHELL_CMD, LoadStr(IDS_TERM_SHELL_CMD), shell_ == 0),
        MenuEntry::MakeItem(IDM_TERM_SHELL_PS, LoadStr(IDS_TERM_SHELL_PS), shell_ == 1)};
    constexpr size_t kMenuHosts = IDM_TERM_SFTP_BASE - IDM_TERM_SSH_BASE;
    std::vector<MenuEntry> ssh, files;
    for (size_t i = 0; i < hosts_.hosts().size() && i < kMenuHosts; i++) {
        std::wstring name = TermHostStore::DisplayName(hosts_.hosts()[i]);
        ssh.push_back(MenuEntry::MakeItem(IDM_TERM_SSH_BASE + static_cast<UINT>(i), name));
        files.push_back(MenuEntry::MakeItem(IDM_TERM_SFTP_BASE + static_cast<UINT>(i), name));
    }
    if (ssh.empty()) {
        ssh.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_TERM_MENU_NO_HOSTS), false, true));
        files.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_TERM_MENU_NO_HOSTS), false, true));
    }
    ssh.push_back(MenuEntry::MakeSeparator());
    ssh.push_back(MenuEntry::MakeItem(IDM_TERM_HOSTS, LoadStr(IDS_TERM_MENU_HOSTS)));
    return {MenuEntry::MakeItem(IDM_TERM_NEW, LoadStr(IDS_TERM_MENU_NEW)),
            MenuEntry::MakeSubmenu(LoadStr(IDS_TERM_MENU_SSH), std::move(ssh)),
            MenuEntry::MakeSubmenu(LoadStr(IDS_TERM_MENU_SFTP), std::move(files)),
            MenuEntry::MakeSubmenu(LoadStr(IDS_TERM_MENU_SERIAL), std::move(ports)),
            MenuEntry::MakeSubmenu(LoadStr(IDS_TERM_MENU_SHELL), std::move(shells)),
            MenuEntry::MakeSeparator()};
}

void TermController::OnCommand(UINT id)
{
    if (id == IDM_TERM_NEW) {
        // Full paths: a bare name is searched in the app's own folder and the current one first.
        wchar_t system[MAX_PATH], comspec[MAX_PATH];
        UINT length = GetSystemDirectoryW(system, MAX_PATH);
        std::wstring dir = length > 0 && length < MAX_PATH ? system : L"C:\\Windows\\System32";
        DWORD n = GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH);
        std::wstring cmd = n > 0 && n < MAX_PATH ? std::wstring(comspec) : dir + L"\\cmd.exe";
        TermWindow::OpenShell(shell_ == 1 ? dir + L"\\WindowsPowerShell\\v1.0\\powershell.exe" : cmd);
    } else if (id >= IDM_TERM_SERIAL_BASE && id < IDM_TERM_SERIAL_BASE + static_cast<UINT>(port_count_)) {
        TermSerialOptions options = options_;
        options.settings_key = RegistrySubkey(product_id_, TMT_IS_BETA != 0);   // where the macros live
        TermWindow::OpenSerial(ports_[id - IDM_TERM_SERIAL_BASE], options);
    } else if (id >= IDM_TERM_SSH_BASE && id < IDM_TERM_SFTP_BASE) {
        size_t index = id - IDM_TERM_SSH_BASE;
        if (index < hosts_.hosts().size())
            OpenHost(hosts_.hosts()[index], false);
    } else if (id >= IDM_TERM_SFTP_BASE && id < IDM_TERM_SFTP_BASE + (IDM_TERM_SFTP_BASE - IDM_TERM_SSH_BASE)) {
        size_t index = id - IDM_TERM_SFTP_BASE;
        if (index < hosts_.hosts().size())
            OpenHost(hosts_.hosts()[index], true);
    } else if (id == IDM_TERM_HOSTS) {
        ManageHosts();
    } else if (id == IDM_TERM_REFRESH) {
        RefreshPorts();
    } else if (id == IDM_TERM_SETTINGS) {
        if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TERM_SERIAL), nullptr, SerialDlgProc,
                            reinterpret_cast<LPARAM>(&options_)) == IDOK)
            SaveSettings();
    } else if (id == IDM_TERM_SHELL_CMD || id == IDM_TERM_SHELL_PS) {
        shell_ = id == IDM_TERM_SHELL_PS ? 1 : 0;
        SaveSettings();
    }
}

void TermController::OpenHost(const TermHost &host, bool sftp)
{
    TermHost target = host;   // a copy: the list may change while the session window is open
    const TermHost *found = hosts_.JumpOf(target);
    if (target.jump_id[0] && !found) {
        // The jump host is gone: never fall back to a direct connection.
        MessageBoxW(nullptr, TermSshErrorText(TermSshCommandError::Jump).c_str(), LoadStr(IDS_TERM_MENU_SSH).c_str(),
                    MB_OK | MB_ICONERROR);
        return;
    }
    TermHost jump = found ? *found : TermHost{};
    if (sftp)
        TermSftpWindow::Open(target, found ? &jump : nullptr);
    else
        TermWindow::OpenSsh(target, found ? &jump : nullptr);
}

void TermController::ManageHosts()
{
    if (!hosts_ok_) {
        MessageBoxW(nullptr, LoadStr(IDS_TERM_ERR_HOSTS_LOAD).c_str(), LoadStr(IDS_TERM_HOSTS_TITLE).c_str(),
                    MB_OK | MB_ICONWARNING);
        hosts_ok_ = true;
    }
    TermHostsChoice choice = TermShowHostsDialog(nullptr, &hosts_);
    if (choice.action == TermHostsChoice::None)
        return;
    if (const TermHost *host = hosts_.Find(choice.host_id.c_str()))
        OpenHost(*host, choice.action == TermHostsChoice::Sftp);
}

void TermController::LoadSettings()
{
    term_config_default(&options_.config);
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RegistrySubkey(product_id_, TMT_IS_BETA != 0).c_str(), 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
        return;
    TermSerialOptions o = options_;
    o.config.baud = ReadDword(key, L"Baud", o.config.baud);
    o.config.data_bits = static_cast<int>(ReadDword(key, L"DataBits", o.config.data_bits));
    o.config.parity = static_cast<TermParity>(ReadDword(key, L"Parity", o.config.parity));
    o.config.stop_bits = static_cast<int>(ReadDword(key, L"StopBits", o.config.stop_bits));
    o.config.flow = static_cast<TermFlow>(ReadDword(key, L"Flow", o.config.flow));
    o.echo = ReadDword(key, L"Echo", 0) != 0;
    o.eol = static_cast<int>(std::min<DWORD>(ReadDword(key, L"LineEnding", 0), 2));
    o.dtr = ReadDword(key, L"Dtr", 1) != 0;
    o.rts = ReadDword(key, L"Rts", 1) != 0;
    if (term_config_valid(&o.config))
        options_ = o;
    shell_ = ReadDword(key, L"Shell", 0) == 1 ? 1 : 0;
    RegCloseKey(key);
}

void TermController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RegistrySubkey(product_id_, TMT_IS_BETA != 0).c_str(), 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    WriteDword(key, L"Baud", options_.config.baud);
    WriteDword(key, L"DataBits", static_cast<DWORD>(options_.config.data_bits));
    WriteDword(key, L"Parity", options_.config.parity);
    WriteDword(key, L"StopBits", static_cast<DWORD>(options_.config.stop_bits));
    WriteDword(key, L"Flow", options_.config.flow);
    WriteDword(key, L"Echo", options_.echo);
    WriteDword(key, L"LineEnding", static_cast<DWORD>(options_.eol));
    WriteDword(key, L"Dtr", options_.dtr);
    WriteDword(key, L"Rts", options_.rts);
    WriteDword(key, L"Shell", static_cast<DWORD>(shell_));
    RegCloseKey(key);
}

} // namespace tmt
