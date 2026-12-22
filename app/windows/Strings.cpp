// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "Strings.h"

#include <windows.h>

#include <cwchar>

namespace tmt {

void InitUiLanguage()
{
    LANGID ui = GetUserDefaultUILanguage();
    LANGID chosen = PRIMARYLANGID(ui) == LANG_VIETNAMESE
        ? MAKELANGID(LANG_VIETNAMESE, SUBLANG_VIETNAMESE_VIETNAM)
        : MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    SetThreadUILanguage(chosen);
}

std::wstring LoadStr(unsigned int id)
{
    const wchar_t *text = nullptr;
    int len = LoadStringW(GetModuleHandleW(nullptr), id, reinterpret_cast<LPWSTR>(&text), 0);
    return len > 0 ? std::wstring(text, static_cast<size_t>(len)) : std::wstring();
}

std::wstring LoadStrWithAppName(unsigned int id)
{
    std::wstring format = LoadStr(id);
    wchar_t text[256];
    if (std::swprintf(text, 256, format.c_str(), TMT_APP_NAME_W) < 0)
        return format;   // too long: show the untranslated placeholder rather than garbage
    return text;
}

std::wstring LoadStrWithArg(unsigned int id, const char *value)
{
    std::wstring format = LoadStr(id);
    std::wstring arg = Utf8ToWide(value);
    // Sized from the inputs: a long process or host name must not overflow into garbage.
    std::wstring buf(format.size() + arg.size() + 1, wchar_t());
    int n = std::swprintf(buf.data(), buf.size(), format.c_str(), arg.c_str());
    if (n < 0)
        return format;
    buf.resize(static_cast<size_t>(n));
    return buf;
}

std::wstring LoadStrWithArgs3(unsigned int id, const char *a, const char *b, const char *c)
{
    std::wstring format = LoadStr(id);
    std::wstring wa = Utf8ToWide(a), wb = Utf8ToWide(b), wc = Utf8ToWide(c);
    std::wstring buf(format.size() + wa.size() + wb.size() + wc.size() + 1, wchar_t());
    int n = std::swprintf(buf.data(), buf.size(), format.c_str(), wa.c_str(), wb.c_str(), wc.c_str());
    if (n < 0)
        return format;
    buf.resize(static_cast<size_t>(n));
    return buf;
}

std::wstring Utf8ToWide(const char *utf8)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (n <= 1)
        return std::wstring();
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out.data(), n);
    return out;
}

std::string WideToUtf8(const std::wstring &wide)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1)
        return std::string();
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

} // namespace tmt
