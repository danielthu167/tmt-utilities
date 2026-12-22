// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "SnapReceipt.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"
extern "C" {
#include "snap_cli.h"
#include "snap_filename.h"
#include "snap_platform.h"
}

#include <shellapi.h>
#include <shlobj.h>

#include <cstring>
#include <ctime>
#include <cwchar>
#include <vector>

namespace tmt {
namespace {
constexpr unsigned kMaxNameAttempts = 999;
bool g_launch_url = false;

const std::wstring &Subkey()
{
    static const std::wstring key = RegistrySubkey(TMT_PRODUCT_ID_W, TMT_IS_BETA != 0);
    return key;
}

// Prod and beta each own a scheme, so a link never reaches the other channel's app.
const char *UrlScheme()
{
    return TMT_IS_BETA ? "tmt-snap-beta" : "tmt-snap";
}

std::wstring KnownFolder(REFKNOWNFOLDERID id)
{
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)))
        out = path;
    CoTaskMemFree(path);
    return out;
}

// One line to stdout or stderr. A GUI program has no console of its own: output goes to the
// redirected handle when there is one (UTF-8), otherwise to the console of the program that
// started this one.
void PrintLine(DWORD which, const std::wstring &text)
{
    HANDLE handle = GetStdHandle(which);
    DWORD type = handle && handle != INVALID_HANDLE_VALUE ? GetFileType(handle) : FILE_TYPE_UNKNOWN;
    DWORD written = 0, mode = 0;
    if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE) {
        std::string utf8 = WideToUtf8(text) + "\n";
        WriteFile(handle, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        return;
    }
    std::wstring line = text + L"\r\n";
    if (type == FILE_TYPE_CHAR && GetConsoleMode(handle, &mode)) {
        WriteConsoleW(handle, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        return;
    }
    static bool attached = AttachConsole(ATTACH_PARENT_PROCESS) != 0;
    if (!attached)
        return;   // started without a console (Explorer, a link): nowhere to print
    HANDLE console = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
    if (console == INVALID_HANDLE_VALUE)
        return;
    WriteConsoleW(console, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(console);
}

std::wstring Usage()
{
    std::wstring format = LoadStr(IDS_SNAP_CLI_USAGE);
    std::wstring exe = std::wstring(TMT_APP_NAME_W) + L".exe", scheme = Utf8ToWide(UrlScheme());
    std::wstring text(format.size() + exe.size() + scheme.size() + 1, wchar_t());
    int n = std::swprintf(text.data(), text.size(), format.c_str(), exe.c_str(), scheme.c_str());
    if (n < 0)
        return format;
    text.resize(static_cast<size_t>(n));
    return text;
}

// path made absolute against the current directory; empty when it is no valid path.
std::wstring AbsolutePath(const char *path)
{
    std::wstring wide = Utf8ToWide(path);
    if (wide.empty())
        return wide;
    wchar_t full[1024];
    DWORD n = GetFullPathNameW(wide.c_str(), 1024, full, nullptr);
    return n > 0 && n < 1024 ? std::wstring(full, n) : std::wstring();
}

// Frames input (owned by the caller), saves it to out_path (empty: a new picture in the save
// folder) and copies it when asked. The saved path, or empty with *error_id set.
std::wstring FrameAndDeliver(const SnapImage *input, double scale, std::wstring out_path, bool copy,
                             unsigned *error_id)
{
    SnapImage *framed = snap_image_receipt(input);
    if (!framed) {
        *error_id = IDS_SNAP_RECEIPT_TOO_SMALL;
        return std::wstring();
    }
    if (out_path.empty())
        out_path = SnapNewOutputPath();
    std::string utf8 = WideToUtf8(out_path);
    bool saved = !utf8.empty() && snap_image_write_png(framed, utf8.c_str(), scale) == SNAP_OK;
    // The clipboard is replaced only for a picture that was saved: a failure leaves it as it was.
    bool copied = !saved || !copy || snap_image_copy_to_clipboard(framed, scale, nullptr) == SNAP_OK;
    snap_image_release(framed);
    if (!saved || !copied) {
        *error_id = saved ? IDS_SNAP_RECEIPT_COPY_FAILED : IDS_SNAP_RECEIPT_SAVE_FAILED;
        return std::wstring();
    }
    return out_path;
}

int RunCommandLine(const SnapCliOptions &options)
{
    if (options.command == SNAP_CLI_HELP) {
        PrintLine(STD_OUTPUT_HANDLE, Usage());
        return SNAP_CLI_EXIT_OK;
    }
    if (options.command == SNAP_CLI_ERROR) {
        unsigned id = options.error == SNAP_CLI_ERR_MISSING_VALUE ? IDS_SNAP_CLI_MISSING_VALUE
                    : options.error == SNAP_CLI_ERR_DUPLICATE ? IDS_SNAP_CLI_DUPLICATE : IDS_SNAP_CLI_UNKNOWN_OPTION;
        PrintLine(STD_ERROR_HANDLE, LoadStrWithArg(id, options.error_arg ? options.error_arg : ""));
        PrintLine(STD_ERROR_HANDLE, Usage());
        return SNAP_CLI_EXIT_USAGE;
    }
    std::wstring in = options.in_path ? AbsolutePath(options.in_path) : std::wstring();
    std::wstring out = options.out_path ? AbsolutePath(options.out_path) : std::wstring();
    if (options.out_path && out.empty()) {
        PrintLine(STD_ERROR_HANDLE, LoadStr(IDS_SNAP_RECEIPT_SAVE_FAILED));
        return SNAP_CLI_EXIT_FAILED;
    }
    double scale = 1.0;
    SnapImage *input = options.in_path ? (in.empty() ? nullptr : snap_image_read(WideToUtf8(in).c_str(), &scale))
                                       : snap_image_from_clipboard(&scale);
    if (!input) {
        PrintLine(STD_ERROR_HANDLE,
                  LoadStr(options.in_path ? IDS_SNAP_RECEIPT_READ_FAILED : IDS_SNAP_RECEIPT_NO_IMAGE));
        return SNAP_CLI_EXIT_FAILED;
    }
    unsigned error_id = IDS_SNAP_RECEIPT_SAVE_FAILED;
    std::wstring path = FrameAndDeliver(input, scale, out, options.copy != 0, &error_id);
    snap_image_release(input);
    if (path.empty()) {
        PrintLine(STD_ERROR_HANDLE, LoadStr(error_id));
        return SNAP_CLI_EXIT_FAILED;
    }
    PrintLine(STD_OUTPUT_HANDLE, path);
    return SNAP_CLI_EXIT_OK;
}
}

std::wstring SnapReadSetting(const wchar_t *name, const std::wstring &fallback)
{
    wchar_t value[1024];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, Subkey().c_str(), name, RRF_RT_REG_SZ, nullptr, value, &size) ==
            ERROR_SUCCESS && value[0])
        return value;
    return fallback;
}

DWORD SnapReadNumber(const wchar_t *name, DWORD fallback)
{
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, Subkey().c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) ==
        ERROR_SUCCESS)
        return value;
    return fallback;
}

void SnapWriteSetting(const wchar_t *name, const std::wstring &value)
{
    if (value.empty()) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, Subkey().c_str(), name);
        return;
    }
    RegSetKeyValueW(HKEY_CURRENT_USER, Subkey().c_str(), name, REG_SZ, value.c_str(),
                    static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

void SnapWriteNumber(const wchar_t *name, DWORD value)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, Subkey().c_str(), name, REG_DWORD, &value, sizeof(value));
}

SnapSaveTo SnapSaveLocation()
{
    return SnapReadSetting(L"SaveTo", L"desktop") == L"pictures" ? SnapSaveTo::Pictures : SnapSaveTo::Desktop;
}

std::wstring SnapOutputFolder()
{
    std::wstring folder;
    if (SnapSaveLocation() == SnapSaveTo::Pictures) {
        folder = KnownFolder(FOLDERID_Pictures);
        if (!folder.empty())
            folder += std::wstring(L"\\") + TMT_APP_NAME_W;
    } else {
        folder = KnownFolder(FOLDERID_Desktop);
    }
    if (folder.empty())
        folder = L".";
    return SnapReadSetting(L"OutputFolder", folder);
}

std::wstring SnapNewOutputPath()
{
    std::wstring folder = SnapOutputFolder();
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    std::string prefix = WideToUtf8(SnapReadSetting(L"OutputPrefix", LoadStr(IDS_SNAP_FILE_PREFIX)));
    std::string joiner = WideToUtf8(LoadStr(IDS_SNAP_FILE_JOINER));
    time_t now = time(nullptr);
    struct tm local;
    localtime_s(&local, &now);
    for (unsigned n = 1; n <= kMaxNameAttempts; n++) {
        char name[512];
        if (snap_format_filename(&local, prefix.c_str(), joiner.c_str(), n, name, sizeof(name)) != 0)
            break;
        std::wstring path = folder + L"\\" + Utf8ToWide(name);
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
            return path;
    }
    return std::wstring();
}

UINT SnapReceiptUrlMessage()
{
    static const UINT message = RegisterWindowMessageW(L"TMTSnapReceiptUrl");
    return message;
}

int SnapHandleLaunch()
{
    int argc = 0;
    LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wide)
        return -1;
    std::vector<std::string> args;
    for (int i = 0; i < argc; i++)
        args.push_back(WideToUtf8(wide[i]));
    LocalFree(wide);
    std::vector<const char *> argv;
    for (const std::string &arg : args)
        argv.push_back(arg.c_str());

    SnapCliOptions options;
    if (snap_cli_parse(argc, argv.data(), &options) != SNAP_CLI_NONE) {
        InitUiLanguage();
        return RunCommandLine(options);
    }
    // A link: Windows passes the whole URL as the first argument. Only the action is read from
    // it; nothing else in the URL or after it is used.
    const char *scheme = UrlScheme();
    size_t n = std::strlen(scheme);
    if (argc < 2 || _strnicmp(args[1].c_str(), scheme, n) != 0 || args[1][n] != ':')
        return -1;
    bool receipt = snap_url_action(args[1].c_str(), scheme) == SNAP_URL_RECEIPT;
    HWND running = FindWindowExW(HWND_MESSAGE, nullptr, kSnapMessageWindowClass, TMT_APP_NAME_W);
    if (running) {
        if (receipt)
            PostMessageW(running, SnapReceiptUrlMessage(), 0, 0);
        return 0;   // an unknown action does nothing
    }
    g_launch_url = receipt;
    return receipt ? -1 : 0;
}

bool SnapTakeLaunchUrl()
{
    bool was = g_launch_url;
    g_launch_url = false;
    return was;
}

void SnapRegisterUrlScheme()
{
    wchar_t exe[1024];
    DWORD n = GetModuleFileNameW(nullptr, exe, 1024);
    if (n == 0 || n >= 1024)
        return;
    std::wstring root = L"Software\\Classes\\" + Utf8ToWide(UrlScheme());
    std::wstring name = std::wstring(L"URL:") + TMT_APP_NAME_W;
    std::wstring command = L"\"" + std::wstring(exe, n) + L"\" \"%1\"";
    const wchar_t empty[] = L"";
    RegSetKeyValueW(HKEY_CURRENT_USER, root.c_str(), nullptr, REG_SZ, name.c_str(),
                    static_cast<DWORD>((name.size() + 1) * sizeof(wchar_t)));
    RegSetKeyValueW(HKEY_CURRENT_USER, root.c_str(), L"URL Protocol", REG_SZ, empty, sizeof(empty));
    RegSetKeyValueW(HKEY_CURRENT_USER, (root + L"\\shell\\open\\command").c_str(), nullptr, REG_SZ, command.c_str(),
                    static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
}

bool SnapReceiptFromClipboard(unsigned *error_id)
{
    double scale = 1.0;
    unsigned error = IDS_SNAP_RECEIPT_NO_IMAGE;
    SnapImage *input = snap_image_from_clipboard(&scale);
    bool ok = false;
    if (input) {
        ok = !FrameAndDeliver(input, scale, std::wstring(), true, &error).empty();
        snap_image_release(input);
    }
    if (!ok && error_id)
        *error_id = error;
    return ok;
}

}
