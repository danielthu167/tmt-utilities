// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>

extern "C" {
#include "term_host.h"
}

namespace tmt {

enum class TermSecretKind { Password, Passphrase };

// Saved SSH passwords and key passphrases: generic credentials of the current user in Windows
// Credential Manager, one per host id and kind, named after this channel's app
// ("<app name>:ssh:<host id>/password"). Secrets never go to a file, the registry or a log.
// The caller wipes what Read returns (TermWipe).
class TermVault {
public:
    static bool Read(const char *host_id, TermSecretKind kind, std::string *out);
    static bool Write(const TermHost &host, TermSecretKind kind, const std::string &secret);
    static bool Delete(const char *host_id, TermSecretKind kind);
    static void DeleteAll(const char *host_id);
    static bool HasAny(const char *host_id);
};

} // namespace tmt
