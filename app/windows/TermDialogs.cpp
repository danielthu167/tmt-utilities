// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermDialogs.h"

#include <commdlg.h>

#include <cstring>
#include <cwchar>
#include <initializer_list>

#include "Strings.h"
#include "TermVault.h"
#include "resource.h"

namespace tmt {
namespace {

std::wstring ItemText(HWND dlg, int id)
{
    int n = GetWindowTextLengthW(GetDlgItem(dlg, id));
    std::wstring text(static_cast<size_t>(n) + 1, L'\0');
    n = GetDlgItemTextW(dlg, id, text.data(), n + 1);
    text.resize(static_cast<size_t>(n > 0 ? n : 0));
    return text;
}

std::wstring Trimmed(std::wstring s)
{
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == L' ' || s[i] == L'\t'))
        i++;
    return s.substr(i);
}

// Copies the UTF-8 form into a fixed field; false when it does not fit (never truncated).
template <size_t N> bool SetField(char (&field)[N], const std::wstring &value)
{
    std::string utf8 = WideToUtf8(value);
    if (utf8.size() >= N)
        return false;
    std::memset(field, 0, N);
    std::memcpy(field, utf8.data(), utf8.size());
    return true;
}

void Warn(HWND owner, unsigned int id)
{
    MessageBoxW(owner, LoadStr(id).c_str(), LoadStr(IDS_TERM_HOST_TITLE).c_str(), MB_OK | MB_ICONWARNING);
}

// ---- Host editor ----

struct EditorState {
    TermHostStore *store;
    TermHost host;       // in: the record to edit; out: the saved record
    bool is_new;
};

void EnableKeyControls(HWND dlg)
{
    BOOL key = SendDlgItemMessageW(dlg, IDC_TERM_HOST_AUTH, CB_GETCURSEL, 0, 0) == TERM_AUTH_KEY;
    EnableWindow(GetDlgItem(dlg, IDC_TERM_HOST_KEY), key);
    EnableWindow(GetDlgItem(dlg, IDC_TERM_HOST_BROWSE), key);
    BOOL agent = SendDlgItemMessageW(dlg, IDC_TERM_HOST_AUTH, CB_GETCURSEL, 0, 0) == TERM_AUTH_AGENT;
    EnableWindow(GetDlgItem(dlg, IDC_TERM_HOST_SECRET), !agent);
}

void BrowseKey(HWND dlg)
{
    wchar_t path[MAX_PATH] = L"";
    std::wstring filter = LoadStr(IDS_TERM_HOST_KEY_ALL);
    filter.append(1, L'\0').append(L"*.*").append(2, L'\0');
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = dlg;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_FORCESHOWHIDDEN;
    if (GetOpenFileNameW(&ofn))
        SetDlgItemTextW(dlg, IDC_TERM_HOST_KEY, path);
}

void InitEditor(HWND dlg, EditorState *st)
{
    const TermHost &h = st->host;
    SetWindowTextW(dlg, LoadStr(IDS_TERM_HOST_TITLE).c_str());
    for (int i = 0; i < 9; i++)
        SetDlgItemTextW(dlg, IDC_TERM_HOST_LBL_BASE + i, LoadStr(IDS_TERM_HOST_LABEL + i).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_BROWSE, LoadStr(IDS_TERM_HOST_BROWSE).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_FORGET, LoadStr(IDS_TERM_HOST_FORGET).c_str());
    SetDlgItemTextW(dlg, IDOK, LoadStr(IDS_TERM_DLG_OK).c_str());
    SetDlgItemTextW(dlg, IDCANCEL, LoadStr(IDS_TERM_DLG_CANCEL).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_LABEL, Utf8ToWide(h.label).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_GROUP, Utf8ToWide(h.group).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_HOST, Utf8ToWide(h.host).c_str());
    SetDlgItemInt(dlg, IDC_TERM_HOST_PORT, static_cast<UINT>(h.port), FALSE);
    SetDlgItemTextW(dlg, IDC_TERM_HOST_USER, Utf8ToWide(h.user).c_str());
    SetDlgItemTextW(dlg, IDC_TERM_HOST_KEY, Utf8ToWide(h.key_path).c_str());
    SendDlgItemMessageW(dlg, IDC_TERM_HOST_SECRET, EM_SETLIMITTEXT, 1024, 0);
    for (unsigned int id = IDS_TERM_AUTH_PASSWORD; id <= IDS_TERM_AUTH_AGENT; id++)
        SendDlgItemMessageW(dlg, IDC_TERM_HOST_AUTH, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(LoadStr(id).c_str()));
    SendDlgItemMessageW(dlg, IDC_TERM_HOST_AUTH, CB_SETCURSEL, static_cast<WPARAM>(h.auth), 0);
    // Jump host: "None", then every other host. Item data = index into the store, -1 for none.
    LRESULT row = SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_ADDSTRING, 0,
                                      reinterpret_cast<LPARAM>(LoadStr(IDS_TERM_HOST_JUMP_NONE).c_str()));
    SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_SETITEMDATA, static_cast<WPARAM>(row), -1);
    SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_SETCURSEL, 0, 0);
    const std::vector<TermHost> &all = st->store->hosts();
    for (size_t i = 0; i < all.size(); i++) {
        if (std::strcmp(all[i].id, h.id) == 0)
            continue;
        row = SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_ADDSTRING, 0,
                                  reinterpret_cast<LPARAM>(TermHostStore::DisplayName(all[i]).c_str()));
        SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_SETITEMDATA, static_cast<WPARAM>(row),
                            static_cast<LPARAM>(i));
        if (std::strcmp(all[i].id, h.jump_id) == 0)
            SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_SETCURSEL, static_cast<WPARAM>(row), 0);
    }
    EnableWindow(GetDlgItem(dlg, IDC_TERM_HOST_FORGET), !st->is_new && TermVault::HasAny(h.id));
    EnableKeyControls(dlg);
}

// Reads the controls into a checked record; false after telling the user what is wrong.
bool ReadEditor(HWND dlg, EditorState *st)
{
    TermHost h = st->host;
    BOOL port_ok = FALSE;
    UINT port = GetDlgItemInt(dlg, IDC_TERM_HOST_PORT, &port_ok, FALSE);
    LRESULT auth = SendDlgItemMessageW(dlg, IDC_TERM_HOST_AUTH, CB_GETCURSEL, 0, 0);
    bool fits = SetField(h.label, Trimmed(ItemText(dlg, IDC_TERM_HOST_LABEL))) &&
                SetField(h.group, Trimmed(ItemText(dlg, IDC_TERM_HOST_GROUP))) &&
                SetField(h.host, Trimmed(ItemText(dlg, IDC_TERM_HOST_HOST))) &&
                SetField(h.user, Trimmed(ItemText(dlg, IDC_TERM_HOST_USER)));
    h.port = port_ok && port <= 65535 ? static_cast<int>(port) : 0;
    h.auth = auth == TERM_AUTH_KEY ? TERM_AUTH_KEY : auth == TERM_AUTH_AGENT ? TERM_AUTH_AGENT : TERM_AUTH_PASSWORD;
    std::memset(h.key_path, 0, sizeof h.key_path);
    if (h.auth == TERM_AUTH_KEY)
        fits = fits && SetField(h.key_path, Trimmed(ItemText(dlg, IDC_TERM_HOST_KEY)));
    std::memset(h.jump_id, 0, sizeof h.jump_id);
    const TermHost *jump = nullptr;
    LRESULT sel = SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_GETCURSEL, 0, 0);
    LRESULT index = sel >= 0 ? SendDlgItemMessageW(dlg, IDC_TERM_HOST_JUMP, CB_GETITEMDATA, static_cast<WPARAM>(sel), 0) : -1;
    if (index >= 0 && static_cast<size_t>(index) < st->store->hosts().size()) {
        jump = &st->store->hosts()[static_cast<size_t>(index)];
        std::memcpy(h.jump_id, jump->id, sizeof h.jump_id);
    }
    if (!fits || !term_host_valid(&h)) {
        Warn(dlg, IDS_TERM_HOST_ERR_INVALID);
        return false;
    }
    if (h.auth == TERM_AUTH_KEY && !term_win_ssh_path_ok(h.key_path)) {
        Warn(dlg, IDS_TERM_HOST_ERR_KEY);
        return false;
    }
    // The same builder a connection uses, with stand-in paths: what it refuses is refused here.
    static TermWinSshArgv probe;
    int rc = term_win_ssh_build(&h, jump, "C:\\ssh.exe", "C:\\known_hosts", 0, &probe);
    if (rc != TERM_WIN_SSH_OK) {
        Warn(dlg, rc == TERM_WIN_SSH_EJUMP ? IDS_TERM_ERR_JUMP_INVALID : IDS_TERM_HOST_ERR_INVALID);
        return false;
    }
    st->host = h;
    return true;
}

INT_PTR CALLBACK EditorProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    EditorState *st = reinterpret_cast<EditorState *>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        InitEditor(dlg, reinterpret_cast<EditorState *>(lp));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_TERM_HOST_AUTH:
            if (HIWORD(wp) == CBN_SELCHANGE)
                EnableKeyControls(dlg);
            return TRUE;
        case IDC_TERM_HOST_BROWSE:
            BrowseKey(dlg);
            return TRUE;
        case IDC_TERM_HOST_FORGET:
            TermVault::DeleteAll(st->host.id);
            EnableWindow(GetDlgItem(dlg, IDC_TERM_HOST_FORGET), FALSE);
            return TRUE;
        case IDOK: {
            TermHost before = st->host;
            if (!ReadEditor(dlg, st))
                return TRUE;
            // A saved secret belongs to the server, account and method it was saved for: what the
            // edit made stale is deleted, so the next prompt of another server never gets it.
            if (!st->is_new) {
                int stale = term_win_stale_secrets(&before, &st->host);
                if (stale & TERM_WIN_STALE_PASSWORD)
                    TermVault::Delete(st->host.id, TermSecretKind::Password);
                if (stale & TERM_WIN_STALE_PASSPHRASE)
                    TermVault::Delete(st->host.id, TermSecretKind::Passphrase);
            }
            // A typed secret is stored for this host: the password, or the key's passphrase.
            std::wstring typed = ItemText(dlg, IDC_TERM_HOST_SECRET);
            SetDlgItemTextW(dlg, IDC_TERM_HOST_SECRET, L"");
            if (!typed.empty() && st->host.auth != TERM_AUTH_AGENT) {
                std::string secret = WideToUtf8(typed);
                TermVault::Write(st->host, st->host.auth == TERM_AUTH_KEY ? TermSecretKind::Passphrase
                                                                          : TermSecretKind::Password,
                                 secret);
                TermWipe(secret);
            }
            TermWipe(typed);
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            SetDlgItemTextW(dlg, IDC_TERM_HOST_SECRET, L"");
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

// ---- Host list ----

struct ListState {
    TermHostStore *store;
    TermHostsChoice choice;
};

int Selected(HWND dlg, const ListState *st)
{
    LRESULT sel = SendDlgItemMessageW(dlg, IDC_TERM_HOSTS_LIST, LB_GETCURSEL, 0, 0);
    return sel >= 0 && static_cast<size_t>(sel) < st->store->hosts().size() ? static_cast<int>(sel) : -1;
}

void EnableRowButtons(HWND dlg, const ListState *st)
{
    BOOL any = Selected(dlg, st) >= 0;
    for (int id : {IDC_TERM_HOSTS_CONNECT, IDC_TERM_HOSTS_SFTP, IDC_TERM_HOSTS_EDIT, IDC_TERM_HOSTS_DELETE})
        EnableWindow(GetDlgItem(dlg, id), any);
}

void FillList(HWND dlg, const ListState *st, int select)
{
    SendDlgItemMessageW(dlg, IDC_TERM_HOSTS_LIST, LB_RESETCONTENT, 0, 0);
    for (const TermHost &h : st->store->hosts()) {
        std::wstring row = TermHostStore::DisplayName(h);
        if (h.label[0]) {
            std::string where = h.user[0] ? std::string(h.user) + "@" + h.host : std::string(h.host);
            row += L"  (" + Utf8ToWide(where.c_str()) + L")";
        }
        SendDlgItemMessageW(dlg, IDC_TERM_HOSTS_LIST, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
    }
    if (select >= 0)
        SendDlgItemMessageW(dlg, IDC_TERM_HOSTS_LIST, LB_SETCURSEL, static_cast<WPARAM>(select), 0);
    EnableRowButtons(dlg, st);
}

void SaveOrWarn(HWND dlg, const ListState *st)
{
    if (!st->store->Save())
        Warn(dlg, IDS_TERM_ERR_HOSTS_SAVE);
}

void AddOrEdit(HWND dlg, ListState *st, int index)
{
    EditorState ed = {st->store, {}, index < 0};
    if (index >= 0) {
        ed.host = st->store->hosts()[static_cast<size_t>(index)];
    } else {
        if (st->store->hosts().size() >= static_cast<size_t>(TermHostStore::kMaxHosts)) {
            Warn(dlg, IDS_TERM_HOST_ERR_FULL);
            return;
        }
        std::string id = TermNewHostId();
        if (id.size() != 36)
            return;
        std::memcpy(ed.host.id, id.c_str(), 37);
        ed.host.port = 22;
        ed.host.auth = TERM_AUTH_PASSWORD;
        wchar_t user[128];
        DWORD n = 128;
        if (GetUserNameW(user, &n))
            SetField(ed.host.user, user);
    }
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TERM_HOST), dlg, EditorProc,
                        reinterpret_cast<LPARAM>(&ed)) != IDOK)
        return;
    if (index >= 0) {
        st->store->hosts()[static_cast<size_t>(index)] = ed.host;
    } else {
        st->store->hosts().push_back(ed.host);
        index = static_cast<int>(st->store->hosts().size()) - 1;
    }
    SaveOrWarn(dlg, st);
    FillList(dlg, st, index);
}

void DeleteHost(HWND dlg, ListState *st, int index)
{
    std::vector<TermHost> &hosts = st->store->hosts();
    TermHost gone = hosts[static_cast<size_t>(index)];
    wchar_t text[512];
    std::swprintf(text, 512, LoadStr(IDS_TERM_HOSTS_CONFIRM_DELETE).c_str(), TermHostStore::DisplayName(gone).c_str());
    if (MessageBoxW(dlg, text, LoadStr(IDS_TERM_HOSTS_TITLE).c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    hosts.erase(hosts.begin() + index);
    for (TermHost &h : hosts)
        if (std::strcmp(h.jump_id, gone.id) == 0)
            std::memset(h.jump_id, 0, sizeof h.jump_id);   // the hosts behind it connect directly
    TermVault::DeleteAll(gone.id);
    SaveOrWarn(dlg, st);
    FillList(dlg, st, hosts.empty() ? -1 : (index < static_cast<int>(hosts.size()) ? index : index - 1));
}

INT_PTR CALLBACK ListProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    ListState *st = reinterpret_cast<ListState *>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st = reinterpret_cast<ListState *>(lp);
        SetWindowTextW(dlg, LoadStr(IDS_TERM_HOSTS_TITLE).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_HOSTS_CONNECT, LoadStr(IDS_TERM_HOSTS_CONNECT).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_HOSTS_SFTP, LoadStr(IDS_TERM_HOSTS_SFTP).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_HOSTS_ADD, LoadStr(IDS_TERM_HOSTS_ADD).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_HOSTS_EDIT, LoadStr(IDS_TERM_HOSTS_EDIT).c_str());
        SetDlgItemTextW(dlg, IDC_TERM_HOSTS_DELETE, LoadStr(IDS_TERM_HOSTS_DELETE).c_str());
        SetDlgItemTextW(dlg, IDCANCEL, LoadStr(IDS_TERM_HOSTS_CLOSE).c_str());
        FillList(dlg, st, st->store->hosts().empty() ? -1 : 0);
        SetForegroundWindow(dlg);
        return TRUE;
    case WM_COMMAND: {
        int index = Selected(dlg, st);
        switch (LOWORD(wp)) {
        case IDC_TERM_HOSTS_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE)
                EnableRowButtons(dlg, st);
            if (HIWORD(wp) != LBN_DBLCLK)
                return TRUE;
            [[fallthrough]];
        case IDC_TERM_HOSTS_CONNECT:
        case IDC_TERM_HOSTS_SFTP:
            if (index < 0)
                return TRUE;
            st->choice.action = LOWORD(wp) == IDC_TERM_HOSTS_SFTP ? TermHostsChoice::Sftp : TermHostsChoice::Connect;
            st->choice.host_id = st->store->hosts()[static_cast<size_t>(index)].id;
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDC_TERM_HOSTS_ADD:
            AddOrEdit(dlg, st, -1);
            return TRUE;
        case IDC_TERM_HOSTS_EDIT:
            if (index >= 0)
                AddOrEdit(dlg, st, index);
            return TRUE;
        case IDC_TERM_HOSTS_DELETE:
            if (index >= 0)
                DeleteHost(dlg, st, index);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

// ---- ssh prompt ----

struct PromptState {
    std::wstring prompt;
    TermPromptKind kind;
    bool offer_save;
    TermPromptResult result;
    HWND *dialog;
};

INT_PTR CALLBACK PromptProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    PromptState *st = reinterpret_cast<PromptState *>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st = reinterpret_cast<PromptState *>(lp);
        if (st->dialog)
            *st->dialog = dlg;
        bool host_key = st->kind == TermPromptKind::HostKey, secret = st->kind == TermPromptKind::Secret;
        SetWindowTextW(dlg, LoadStr(host_key ? IDS_TERM_HOSTKEY_TITLE : IDS_TERM_PROMPT_TITLE).c_str());
        std::wstring text;   // an edit control wants CR LF
        for (wchar_t c : st->prompt) {
            if (c == L'\n' && (text.empty() || text.back() != L'\r'))
                text += L'\r';
            text += c;
        }
        SetDlgItemTextW(dlg, IDC_TERM_PROMPT_TEXT, text.c_str());
        SetDlgItemTextW(dlg, IDC_TERM_PROMPT_SAVE, LoadStr(IDS_TERM_PROMPT_SAVE).c_str());
        SetDlgItemTextW(dlg, IDOK, LoadStr(host_key ? IDS_TERM_HOSTKEY_ACCEPT : IDS_TERM_DLG_OK).c_str());
        SetDlgItemTextW(dlg, IDCANCEL, LoadStr(IDS_TERM_DLG_CANCEL).c_str());
        ShowWindow(GetDlgItem(dlg, IDC_TERM_PROMPT_SECRET), secret ? SW_SHOW : SW_HIDE);
        ShowWindow(GetDlgItem(dlg, IDC_TERM_PROMPT_EDIT), !secret && !host_key ? SW_SHOW : SW_HIDE);
        ShowWindow(GetDlgItem(dlg, IDC_TERM_PROMPT_SAVE), secret && st->offer_save ? SW_SHOW : SW_HIDE);
        SendDlgItemMessageW(dlg, IDC_TERM_PROMPT_SECRET, EM_SETLIMITTEXT, 1024, 0);
        SendDlgItemMessageW(dlg, IDC_TERM_PROMPT_EDIT, EM_SETLIMITTEXT, 1024, 0);
        SetForegroundWindow(dlg);
        if (host_key) {
            // Cancel is the default: Enter must not accept an unknown host key.
            SendMessageW(dlg, DM_SETDEFID, IDCANCEL, 0);
            SetFocus(GetDlgItem(dlg, IDCANCEL));
        } else {
            SetFocus(GetDlgItem(dlg, secret ? IDC_TERM_PROMPT_SECRET : IDC_TERM_PROMPT_EDIT));
        }
        return FALSE;   // the focus was set here
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL)) {
        int field = st->kind == TermPromptKind::Secret ? IDC_TERM_PROMPT_SECRET : IDC_TERM_PROMPT_EDIT;
        if (LOWORD(wp) == IDOK) {
            st->result.accepted = true;
            if (st->kind != TermPromptKind::HostKey) {
                std::wstring typed = ItemText(dlg, field);
                st->result.answer = WideToUtf8(typed);
                TermWipe(typed);
            }
            st->result.save = st->kind == TermPromptKind::Secret && st->offer_save &&
                              IsDlgButtonChecked(dlg, IDC_TERM_PROMPT_SAVE) == BST_CHECKED;
        }
        SetDlgItemTextW(dlg, field, L"");
        if (st->dialog)
            *st->dialog = nullptr;
        EndDialog(dlg, LOWORD(wp));
        return TRUE;
    }
    return FALSE;
}

} // namespace

TermPromptResult TermShowPrompt(HWND owner, const std::wstring &prompt, TermPromptKind kind, bool offer_save,
                                HWND *dialog)
{
    PromptState st = {prompt, kind, offer_save, {}, dialog};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TERM_PROMPT), owner, PromptProc,
                        reinterpret_cast<LPARAM>(&st)) != IDOK)
        st.result.accepted = false;
    if (dialog)
        *dialog = nullptr;
    return st.result;
}

void TermCancelPrompt(HWND dialog)
{
    if (dialog && IsWindow(dialog))
        SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

TermHostsChoice TermShowHostsDialog(HWND owner, TermHostStore *store)
{
    ListState st = {store, {}};
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TERM_HOSTS), owner, ListProc,
                    reinterpret_cast<LPARAM>(&st));
    return st.choice;
}

} // namespace tmt
