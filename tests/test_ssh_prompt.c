// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ssh_prompt.h"
#include "test_util.h"
#include <string.h>

static SshPromptKind k(const char *s) { return ssh_prompt_classify(s, strlen(s)); }

static const char *kHostKey =
    "The authenticity of host 'x (1.2.3.4)' can't be established.\n"
    "ED25519 key fingerprint is SHA256:abc.\n"
    "Are you sure you want to continue connecting (yes/no/[fingerprint])? ";

static void test_classify(void)
{
    CHECK(k(kHostKey) == SSH_PROMPT_HOST_KEY);
    CHECK(k("alice@example.com's password: ") == SSH_PROMPT_SECRET);
    CHECK(k("Enter passphrase for key '/k': ") == SSH_PROMPT_SECRET);
    CHECK(k("(alice@example.com) Password: ") == SSH_PROMPT_SECRET);
    CHECK(k("(alice@example.com) Verification code: ") == SSH_PROMPT_OTHER);
    CHECK(k("Please type 'yes' to continue") == SSH_PROMPT_OTHER);
}

static void test_spoof(void)
{
    /* Server kbd-int text copying the host-key wording must not open the host-key sheet. */
    char buf[512];
    strcpy(buf, "(alice@example.com) ");
    strcat(buf, kHostKey);
    CHECK(k(buf) == SSH_PROMPT_OTHER);
    CHECK(k("(a@b) Confirm fingerprint (yes/no)? ") == SSH_PROMPT_OTHER);
    /* Unanchored host-key words alone are not a host-key prompt. */
    CHECK(k("Check the fingerprint (yes/no)? ") == SSH_PROMPT_OTHER);
    CHECK(k("x The authenticity of host 'h' (yes/no/[fingerprint])? ") == SSH_PROMPT_OTHER);
}

static void test_kbd_prefix(void)
{
    const char *p = "(alice@example.com) Password:";
    CHECK(ssh_prompt_kbd_prefix_len(p, strlen(p)) == strlen("(alice@example.com) "));
    CHECK(ssh_prompt_kbd_prefix_len("alice@x's password:", 19) == 0);
    CHECK(ssh_prompt_kbd_prefix_len("(no at sign) x", 14) == 0);
    CHECK(ssh_prompt_kbd_prefix_len("(a@b\n) x", 8) == 0);
    /* ssh does not truncate this prefix: a 200-char user and host still match. */
    char big[600];
    memset(big, 0, sizeof big);
    big[0] = '(';
    memset(big + 1, 'u', 200);
    big[201] = '@';
    memset(big + 202, 'h', 200);
    strcpy(big + 402, ") Password:");
    CHECK(ssh_prompt_kbd_prefix_len(big, strlen(big)) == 404);
    CHECK(k(big) == SSH_PROMPT_SECRET);
}

int main(void)
{
    test_classify();
    test_spoof();
    test_kbd_prefix();
    return TEST_RESULT();
}
