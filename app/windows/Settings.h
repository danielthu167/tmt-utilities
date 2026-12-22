// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>

namespace tmt {
// Registry key under HKCU for a product's settings: `Software\TMT\<Product>`, and
// `Software\TMT\<Product> Beta` for the beta channel. <Product> is the product id with
// its first letter upper-cased (`pulse` -> `Pulse`). Pure: no registry access.
inline std::wstring RegistrySubkey(const std::wstring &product_id, bool beta)
{
    std::wstring name = product_id;
    if (!name.empty() && name[0] >= L'a' && name[0] <= L'z')
        name[0] = static_cast<wchar_t>(name[0] - L'a' + L'A');
    return L"Software\\TMT\\" + name + (beta ? L" Beta" : L"");
}
// HKCU\Software\Microsoft\Windows\CurrentVersion\Run, value TMT_APP_NAME_W.
bool IsLaunchAtStartupEnabled();
bool SetLaunchAtStartup(bool enabled);
}
