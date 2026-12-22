// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ssh_secret.h"
#include "test_util.h"

static TermHost make(const char *host, const char *user)
{
    TermHost h;
    memset(&h, 0, sizeof h);
    snprintf(h.id, sizeof h.id, "%s", "11111111-1111-1111-1111-111111111111");
    snprintf(h.host, sizeof h.host, "%s", host);
    snprintf(h.user, sizeof h.user, "%s", user);
    h.port = 22;
    h.auth = TERM_AUTH_PASSWORD;
    return h;
}

static SshSecretKind kind(const char *prompt, const TermHost *h, int flags)
{
    return ssh_secret_kind_for_prompt(prompt, strlen(prompt), h, "local", NULL, flags);
}

int main(void)
{
    TermHost h = make("Example.COM", "root");

    /* ssh's own password prompt for this host (ssh prints the host in lower case). */
    CHECK(kind("root@example.com's password: ", &h, 0) == SSH_SECRET_PASSWORD);
    CHECK(kind("  root@example.com's password:\r\n", &h, 0) == SSH_SECRET_PASSWORD);
    CHECK(kind("(root@example.com) Password: ", &h, 0) == SSH_SECRET_PASSWORD);
    CHECK(kind("(root@example.com) PASSWORD:", &h, 0) == SSH_SECRET_PASSWORD);

    /* Another host or user (a jump host), or server-worded text: never. */
    CHECK(kind("root@jump.example.com's password: ", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("admin@example.com's password: ", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("root@example.com's password: extra", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("xroot@example.com's password:", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("root@Example.COM's password:", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("(root@example.com) Verification code: ", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("(root@example.com) Password: again", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("(root@evil.com) root@example.com's password:", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("Password:", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("", &h, 0) == SSH_SECRET_NONE);
    CHECK(kind("The authenticity of host 'example.com' can't be established.", &h, 0) == SSH_SECRET_NONE);

    /* No user saved: the local user stands in. */
    {
        TermHost n = make("example.com", "");
        CHECK(kind("local@example.com's password:", &n, 0) == SSH_SECRET_PASSWORD);
        CHECK(kind("root@example.com's password:", &n, 0) == SSH_SECRET_NONE);
        CHECK(ssh_secret_kind_for_prompt("x", 1, &n, NULL, NULL, 0) == SSH_SECRET_NONE);
        CHECK(ssh_secret_kind_for_prompt("@example.com's password:", 24, &n, "", NULL, 0) == SSH_SECRET_NONE);
    }

    /* The user is cut to 30 bytes in the password prompt, not in the keyboard-interactive one. */
    {
        TermHost l = make("example.com", "abcdefghijklmnopqrstuvwxyz0123456789");
        CHECK(kind("abcdefghijklmnopqrstuvwxyz0123@example.com's password:", &l, 0) == SSH_SECRET_PASSWORD);
        CHECK(kind("abcdefghijklmnopqrstuvwxyz0123456789@example.com's password:", &l, 0) == SSH_SECRET_NONE);
        CHECK(kind("(abcdefghijklmnopqrstuvwxyz0123456789@example.com) Password:", &l, 0) == SSH_SECRET_PASSWORD);
        CHECK(kind("(abcdefghijklmnopqrstuvwxyz0123@example.com) Password:", &l, 0) == SSH_SECRET_NONE);
    }

    /* Key passphrase: only with key auth, only for this host's key. */
    {
        TermHost k = make("example.com", "root");
        k.auth = TERM_AUTH_KEY;
        snprintf(k.key_path, sizeof k.key_path, "%s", "C:\\Users\\me\\.ssh\\id_ed25519");
        CHECK(kind("Enter passphrase for key 'C:\\Users\\me\\.ssh\\id_ed25519': ", &k, 0) == SSH_SECRET_PASSPHRASE);
        CHECK(kind("Enter passphrase for key 'C:\\Users\\me\\.ssh\\other': ", &k, 0) == SSH_SECRET_NONE);
        CHECK(kind("Enter passphrase for key 'C:\\Users\\me\\.ssh\\id_ed25519.old': ", &k, 0) == SSH_SECRET_NONE);
        CHECK(kind("Enter passphrase for key 'c:/users/me/.ssh/id_ed25519': ", &k, 0) == SSH_SECRET_NONE);
        CHECK(kind("Enter passphrase for key 'c:/users/me/.ssh/id_ed25519': ", &k, SSH_SECRET_WINDOWS_PATHS) ==
              SSH_SECRET_PASSPHRASE);
        CHECK(ssh_secret_kind_for_prompt("Enter passphrase for key '/home/me/k': ", 37, &k, "local", "/home/me/k", 0) ==
              SSH_SECRET_PASSPHRASE);
        k.auth = TERM_AUTH_PASSWORD;
        CHECK(kind("Enter passphrase for key 'C:\\Users\\me\\.ssh\\id_ed25519': ", &k, 0) == SSH_SECRET_NONE);
        CHECK(kind("root@example.com's password:", &k, 0) == SSH_SECRET_PASSWORD);
    }

    /* A jump host that would print the target's own prompt. */
    {
        TermHost j = make("EXAMPLE.com", "root");
        TermHost o = make("jump.example.com", "root");
        TermHost n = make("example.com", "");
        CHECK(ssh_secret_jump_ambiguous(&h, &j, "local") == 1);
        CHECK(ssh_secret_jump_ambiguous(&h, &o, "local") == 0);
        CHECK(ssh_secret_jump_ambiguous(&h, &n, "local") == 0);
        CHECK(ssh_secret_jump_ambiguous(&h, &n, "root") == 1);
        CHECK(ssh_secret_jump_ambiguous(&h, NULL, "local") == 0);
        /* The local account may be printed in either case. */
        CHECK(ssh_secret_jump_ambiguous(&h, &n, "ROOT") == 1);
        CHECK(ssh_secret_jump_ambiguous(&n, &h, "Root") == 1);
        CHECK(ssh_secret_jump_ambiguous(&n, &n, NULL) == 1);
        {
            /* Two saved users differ by case: ssh prints each as saved, the prompts differ. */
            TermHost u = make("example.com", "Root");
            CHECK(ssh_secret_jump_ambiguous(&h, &u, "local") == 0);
            CHECK(kind("Root@example.com's password:", &h, 0) == SSH_SECRET_NONE);
        }
        {
            /* Users that differ only after byte 30 print the same password prompt. */
            TermHost a = make("example.com", "abcdefghijklmnopqrstuvwxyz0123456789");
            TermHost b = make("example.com", "abcdefghijklmnopqrstuvwxyz0123-other");
            TermHost c = make("example.com", "abcdefghijklmnopqrstuvwxyz012x456789");
            TermHost d = make("example.com", "abcdefghijklmnopqrstuvwxyz0123");
            TermHost e = make("example.com", "abcdefghijklmnopqrstuvwxyz012");
            CHECK(ssh_secret_jump_ambiguous(&a, &b, "local") == 1);
            CHECK(kind("abcdefghijklmnopqrstuvwxyz0123@example.com's password:", &a, 0) == SSH_SECRET_PASSWORD);
            CHECK(kind("abcdefghijklmnopqrstuvwxyz0123@example.com's password:", &b, 0) == SSH_SECRET_PASSWORD);
            CHECK(ssh_secret_jump_ambiguous(&a, &c, "local") == 0);
            CHECK(ssh_secret_jump_ambiguous(&a, &d, "local") == 1);
            CHECK(ssh_secret_jump_ambiguous(&d, &a, "local") == 1);
            CHECK(ssh_secret_jump_ambiguous(&a, &e, "local") == 0);
            CHECK(ssh_secret_jump_ambiguous(&e, &a, "local") == 0);
        }
    }
    return TEST_RESULT();
}
