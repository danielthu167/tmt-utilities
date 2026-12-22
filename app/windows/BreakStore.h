// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

extern "C" {
#include "break_stats.h"
}

namespace tmt {

// Break's per-user registry values under `Software\TMT\Break[ Beta]`: DWORD/SZ settings and
// today's totals as the break_stats_format text. Reads fall back silently; use from the UI thread.
class BreakStore {
public:
    explicit BreakStore(std::wstring subkey) : subkey_(std::move(subkey)) {}

    DWORD GetDword(const wchar_t *name, DWORD fallback) const;
    void SetDword(const wchar_t *name, DWORD value) const;
    std::wstring GetString(const wchar_t *name) const;
    void SetString(const wchar_t *name, const std::wstring &value) const;
    void Remove(const wchar_t *name) const;

    // False when nothing valid is stored.
    bool LoadStats(BreakStats *out) const;
    void SaveStats(const BreakStats &stats) const;

private:
    std::wstring subkey_;
};

} // namespace tmt
