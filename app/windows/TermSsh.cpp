// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermSsh.h"

#include <bcrypt.h>
#include <dpapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "Strings.h"
#include "resource.h"

namespace tmt {
namespace {

bool ReadFileBytes(const std::wstring &path, std::vector<unsigned char> *out, bool *missing)
{
    *missing = false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        *missing = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
        return false;
    }
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart >= 0 && size.QuadPart < (4 << 20);
    if (ok) {
        out->resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = out->empty() || (ReadFile(f, out->data(), static_cast<DWORD>(out->size()), &got, nullptr) &&
                              got == out->size());
    }
    CloseHandle(f);
    return ok;
}

bool WriteFileAtomic(const std::wstring &path, const unsigned char *data, size_t n)
{
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    DWORD put = 0;
    bool ok = WriteFile(f, data, static_cast<DWORD>(n), &put, nullptr) && put == n && FlushFileBuffers(f);
    CloseHandle(f);
    ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok)
        DeleteFileW(tmp.c_str());
    return ok;
}

} // namespace

std::wstring TermDataDir()
{
    PWSTR raw = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &raw)) && raw)
        dir = std::wstring(raw) + L"\\" TMT_APP_NAME_W;
    CoTaskMemFree(raw);
    if (dir.empty())
        return dir;
    if (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return std::wstring();
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return std::wstring();   // a link in place of the folder is not ours
    return dir;
}

std::wstring TermKnownHostsPath()
{
    std::wstring dir = TermDataDir();
    return dir.empty() ? dir : dir + L"\\known_hosts";
}

std::wstring TermSshExePath()
{
    wchar_t root[MAX_PATH];
    UINT n = GetSystemWindowsDirectoryW(root, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return std::wstring();
    std::wstring path = std::wstring(root) + L"\\System32\\OpenSSH\\ssh.exe";
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY))
        return std::wstring();
    return path;
}

std::vector<std::string> TermSshEnvironment()
{
    // ssh.exe does not start without ProgramData and SystemRoot; the rest is what it reads to
    // find the user's home, the agent pipe and cmd.exe.
    static const wchar_t *const kKeep[] = {
        L"ALLUSERSPROFILE", L"APPDATA", L"COMPUTERNAME", L"ComSpec", L"HOMEDRIVE", L"HOMEPATH",
        L"LOCALAPPDATA", L"ProgramData", L"SSH_AUTH_SOCK", L"SystemDrive", L"SystemRoot", L"TEMP",
        L"TMP", L"USERDOMAIN", L"USERNAME", L"USERPROFILE", L"windir"};
    std::vector<std::string> env;
    wchar_t value[4096];
    for (const wchar_t *key : kKeep) {
        DWORD n = GetEnvironmentVariableW(key, value, 4096);
        if (n > 0 && n < 4096)
            env.push_back(WideToUtf8(std::wstring(key) + L"=" + value));
    }
    wchar_t sys[MAX_PATH];
    UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n > 0 && n < MAX_PATH)
        env.push_back("PATH=" + WideToUtf8(sys));
    env.push_back("TERM=xterm-256color");
    TermSortEnvironment(&env);
    return env;
}

void TermSortEnvironment(std::vector<std::string> *env)
{
    std::sort(env->begin(), env->end(), [](const std::string &a, const std::string &b) {
        return _stricmp(a.c_str(), b.c_str()) < 0;
    });
}

std::string TermNewHostId()
{
    unsigned char b[16];
    if (BCryptGenRandom(nullptr, b, sizeof b, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return std::string();
    b[6] = static_cast<unsigned char>((b[6] & 0x0F) | 0x40);
    b[8] = static_cast<unsigned char>((b[8] & 0x3F) | 0x80);
    char id[40];
    std::snprintf(id, sizeof id, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", b[0],
                  b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    return id;
}

void TermWipe(std::string &s)
{
    if (!s.empty())
        SecureZeroMemory(s.data(), s.size());
    s.clear();
}

void TermWipe(std::wstring &s)
{
    if (!s.empty())
        SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t));
    s.clear();
}

TermSshCommandError TermBuildSshCommand(const TermHost &host, const TermHost *jump, bool sftp,
                                        TermWinSshArgv *out)
{
    std::wstring exe = TermSshExePath();
    if (exe.empty())
        return TermSshCommandError::NoOpenSsh;
    std::wstring known = TermKnownHostsPath();
    if (known.empty())
        return TermSshCommandError::DataDir;
    int rc = term_win_ssh_build(&host, jump, WideToUtf8(exe).c_str(), WideToUtf8(known).c_str(), sftp ? 1 : 0, out);
    if (rc == TERM_WIN_SSH_EJUMP)
        return TermSshCommandError::Jump;
    return rc == TERM_WIN_SSH_OK ? TermSshCommandError::None : TermSshCommandError::Host;
}

std::wstring TermSshErrorText(TermSshCommandError error)
{
    switch (error) {
    case TermSshCommandError::NoOpenSsh: return LoadStr(IDS_TERM_ERR_NO_OPENSSH);
    case TermSshCommandError::DataDir:   return LoadStr(IDS_TERM_ERR_DATA_DIR);
    case TermSshCommandError::Jump:      return LoadStr(IDS_TERM_ERR_JUMP_INVALID);
    default:                             return LoadStr(IDS_TERM_ERR_HOST_INVALID);
    }
}

bool TermHostStore::Load()
{
    hosts_.clear();
    std::wstring dir = TermDataDir();
    if (dir.empty())
        return false;
    std::vector<unsigned char> sealed;
    bool missing = false;
    if (!ReadFileBytes(dir + L"\\hosts.bin", &sealed, &missing))
        return missing;
    DATA_BLOB in = {static_cast<DWORD>(sealed.size()), sealed.data()}, plain = {};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain))
        return false;
    std::vector<TermHost> decoded(kMaxHosts);
    int n = term_host_decode(plain.pbData, plain.cbData, decoded.data(), kMaxHosts);
    SecureZeroMemory(plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
    if (n < 0)
        return false;
    // The codec does not validate: a record that fails the check is dropped, never used.
    for (int i = 0; i < n; i++)
        if (term_host_valid(&decoded[static_cast<size_t>(i)]))
            hosts_.push_back(decoded[static_cast<size_t>(i)]);
    return true;
}

bool TermHostStore::Save() const
{
    std::wstring dir = TermDataDir();
    if (dir.empty() || hosts_.size() > static_cast<size_t>(kMaxHosts))
        return false;
    std::vector<unsigned char> plain(64 + hosts_.size() * sizeof(TermHost));
    size_t n = term_host_encode(hosts_.data(), static_cast<int>(hosts_.size()), plain.data(), plain.size());
    if (n == 0)
        return false;
    DATA_BLOB in = {static_cast<DWORD>(n), plain.data()}, sealed = {};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &sealed))
        return false;
    bool ok = WriteFileAtomic(dir + L"\\hosts.bin", sealed.pbData, sealed.cbData);
    LocalFree(sealed.pbData);
    return ok;
}

const TermHost *TermHostStore::Find(const char *id) const
{
    if (!id || !*id)
        return nullptr;
    for (const TermHost &h : hosts_)
        if (std::strcmp(h.id, id) == 0)
            return &h;
    return nullptr;
}

const TermHost *TermHostStore::JumpOf(const TermHost &host) const
{
    return Find(host.jump_id);
}

std::wstring TermHostStore::DisplayName(const TermHost &host)
{
    if (host.label[0])
        return Utf8ToWide(host.label);
    std::string s = host.user[0] ? std::string(host.user) + "@" + host.host : std::string(host.host);
    return Utf8ToWide(s.c_str());
}

} // namespace tmt
