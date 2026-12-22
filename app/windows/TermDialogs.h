// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <windows.h>

#include <string>

#include "TermSsh.h"

namespace tmt {

// What the user asked for when the host list closed.
struct TermHostsChoice {
    enum Action { None, Connect, Sftp };
    Action action = None;
    std::string host_id;
};

// The saved-hosts window: add, edit, delete, connect. Changes are saved as they are made.
TermHostsChoice TermShowHostsDialog(HWND owner, TermHostStore *store);

enum class TermPromptKind { Secret, HostKey, Other };
struct TermPromptResult {
    bool accepted = false;
    std::string answer;   // UTF-8; the caller wipes it (TermWipe)
    bool save = false;    // only when the save box was offered
};

// Shows one ssh prompt, verbatim. Secret: a masked field (plus "save" when offer_save).
// HostKey: the text with Cancel as the default button and a "trust" button. Other: a plain field.
// `dialog` (optional) holds the window while it is open and null otherwise, so the caller can
// close a prompt nobody is waiting for any more with TermCancelPrompt.
TermPromptResult TermShowPrompt(HWND owner, const std::wstring &prompt, TermPromptKind kind, bool offer_save,
                                HWND *dialog = nullptr);
// Closes an open prompt as if Cancel was pressed (whatever was typed is cleared, not returned).
void TermCancelPrompt(HWND dialog);

} // namespace tmt
