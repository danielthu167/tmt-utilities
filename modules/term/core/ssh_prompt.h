// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_SSH_PROMPT_H
#define TMT_TERM_SSH_PROMPT_H

/* ssh_prompt.h — classify ssh askpass prompt text (secret vs host-key confirmation vs other),
 * anchored against a malicious server spoofing the wording. */

#include <stddef.h>

typedef enum { SSH_PROMPT_OTHER = 0, SSH_PROMPT_SECRET = 1, SSH_PROMPT_HOST_KEY = 2 } SshPromptKind;

/* Length of ssh's keyboard-interactive "(user@host) " prefix at p[0], or 0.
 * sshconnect2.c input_userauth_info_req: "(%s@%s) %s", no length limit. */
size_t ssh_prompt_kbd_prefix_len(const char *p, size_t n);
SshPromptKind ssh_prompt_classify(const char *p, size_t n);

#endif /* TMT_TERM_SSH_PROMPT_H */
