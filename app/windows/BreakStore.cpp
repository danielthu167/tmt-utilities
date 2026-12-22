// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakStore.h"

#include "Strings.h"

namespace tmt {
namespace {

const wchar_t kStatsValue[] = L"Stats";

class Key {
public:
    Key(const std::wstring &subkey, bool write)
    {
        LONG rc = write ? RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr,
                                          &key_, nullptr)
                        : RegOpenKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, KEY_READ, &key_);
        if (rc != ERROR_SUCCESS)
            key_ = nullptr;
    }
    ~Key()
    {
        if (key_)
            RegCloseKey(key_);
    }
    Key(const Key &) = delete;
    Key &operator=(const Key &) = delete;
    HKEY get() const { return key_; }

private:
    HKEY key_ = nullptr;
};

} // namespace

DWORD BreakStore::GetDword(const wchar_t *name, DWORD fallback) const
{
    Key key(subkey_, false);
    DWORD value = 0, size = sizeof(value), type = 0;
    if (!key.get() ||
        RegQueryValueExW(key.get(), name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return fallback;
    return value;
}

void BreakStore::SetDword(const wchar_t *name, DWORD value) const
{
    Key key(subkey_, true);
    if (key.get())
        RegSetValueExW(key.get(), name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
}

std::wstring BreakStore::GetString(const wchar_t *name) const
{
    Key key(subkey_, false);
    DWORD size = 0, type = 0;
    if (!key.get() || RegQueryValueExW(key.get(), name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
        type != REG_SZ || size < sizeof(wchar_t))
        return std::wstring();
    std::wstring text(size / sizeof(wchar_t), L'\0');
    if (RegQueryValueExW(key.get(), name, nullptr, &type, reinterpret_cast<BYTE *>(&text[0]), &size) != ERROR_SUCCESS)
        return std::wstring();
    text.resize(wcsnlen(text.c_str(), text.size()));
    return text;
}

void BreakStore::SetString(const wchar_t *name, const std::wstring &value) const
{
    Key key(subkey_, true);
    if (key.get())
        RegSetValueExW(key.get(), name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

void BreakStore::Remove(const wchar_t *name) const
{
    Key key(subkey_, true);
    if (key.get())
        RegDeleteValueW(key.get(), name);
}

bool BreakStore::LoadStats(BreakStats *out) const
{
    std::string text = WideToUtf8(GetString(kStatsValue));
    return !text.empty() && break_stats_parse(text.c_str(), out) == 0;
}

void BreakStore::SaveStats(const BreakStats &stats) const
{
    char text[128];
    if (break_stats_format(&stats, text, sizeof(text)) < 0)
        return;
    SetString(kStatsValue, Utf8ToWide(text));
}

} // namespace tmt
