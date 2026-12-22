// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>

namespace tmt {
// Call once on the UI thread before loading any string.
void InitUiLanguage();
std::wstring LoadStr(unsigned int id);
// Loads a string whose only %ls is the channel app name (TMT_APP_NAME_W).
std::wstring LoadStrWithAppName(unsigned int id);
// Loads a string with one %ls and fills it with a UTF-8 value.
std::wstring LoadStrWithArg(unsigned int id, const char *value);
// Loads a string with three %ls and fills them with UTF-8 values.
std::wstring LoadStrWithArgs3(unsigned int id, const char *a, const char *b, const char *c);
std::wstring Utf8ToWide(const char *utf8);
std::string WideToUtf8(const std::wstring &wide);
}
