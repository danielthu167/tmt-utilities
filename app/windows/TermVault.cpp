// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "TermVault.h"

#include <windows.h>

#include <wincred.h>

#include <cstring>
#include <initializer_list>

#include "Strings.h"

namespace tmt {
namespace {

// Empty when the id is not a host id (36 characters of hex digits and '-').
std::wstring Target(const char *host_id, TermSecretKind kind)
{
    if (!host_id || std::strlen(host_id) != 36)
        return std::wstring();
    for (const char *p = host_id; *p; p++) {
        bool hex = (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F');
        if (!hex && *p != '-')
            return std::wstring();
    }
    return std::wstring(TMT_APP_NAME_W L":ssh:") + Utf8ToWide(host_id) +
           (kind == TermSecretKind::Passphrase ? L"/passphrase" : L"/password");
}

} // namespace

bool TermVault::Read(const char *host_id, TermSecretKind kind, std::string *out)
{
    std::wstring target = Target(host_id, kind);
    PCREDENTIALW cred = nullptr;
    if (target.empty() || !CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred))
        return false;
    out->assign(reinterpret_cast<const char *>(cred->CredentialBlob), cred->CredentialBlobSize);
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return true;
}

bool TermVault::Write(const TermHost &host, TermSecretKind kind, const std::string &secret)
{
    std::wstring target = Target(host.id, kind);
    if (target.empty() || secret.empty() || secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
        return false;
    std::string who = host.user[0] ? std::string(host.user) + "@" + host.host : std::string(host.host);
    std::wstring user = Utf8ToWide(who.c_str());
    if (user.size() > CRED_MAX_USERNAME_LENGTH)
        user.resize(CRED_MAX_USERNAME_LENGTH);
    CREDENTIALW cred = {};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target.data();
    cred.CredentialBlobSize = static_cast<DWORD>(secret.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(secret.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;   // this user, this PC; never roamed
    cred.UserName = user.data();
    return CredWriteW(&cred, 0) != FALSE;
}

bool TermVault::Delete(const char *host_id, TermSecretKind kind)
{
    std::wstring target = Target(host_id, kind);
    if (target.empty())
        return false;
    return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}

void TermVault::DeleteAll(const char *host_id)
{
    Delete(host_id, TermSecretKind::Password);
    Delete(host_id, TermSecretKind::Passphrase);
}

bool TermVault::HasAny(const char *host_id)
{
    for (TermSecretKind kind : {TermSecretKind::Password, TermSecretKind::Passphrase}) {
        std::wstring target = Target(host_id, kind);
        PCREDENTIALW cred = nullptr;
        if (!target.empty() && CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred)) {
            SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
            CredFree(cred);
            return true;
        }
    }
    return false;
}

} // namespace tmt
