// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_codec.h"
#include "term_win_ssh.h"
#include "term_win_util.h"
#include "test_util.h"

static const char kSsh[] = "C:\\Windows\\System32\\OpenSSH\\ssh.exe";
static const char kKnown[] = "C:\\Users\\me\\AppData\\Local\\TMT Term\\known_hosts";

static TermHost make(const char *id, const char *host, const char *user, int port)
{
    TermHost h;
    memset(&h, 0, sizeof h);
    snprintf(h.id, sizeof h.id, "%s", id);
    snprintf(h.host, sizeof h.host, "%s", host);
    snprintf(h.user, sizeof h.user, "%s", user);
    h.port = port;
    h.auth = TERM_AUTH_PASSWORD;
    return h;
}

#define ID_A "11111111-1111-1111-1111-111111111111"
#define ID_B "22222222-2222-2222-2222-222222222222"

static void line(const TermWinSshArgv *a, char *out, size_t cap)
{
    CHECK(term_win_quote_cmdline((const char *const *)a->argv, out, cap) == 0);
}

static int build(const TermHost *h, const TermHost *j, int sftp, TermWinSshArgv *a)
{
    return term_win_ssh_build(h, j, kSsh, kKnown, sftp, a);
}

int main(void)
{
    static TermWinSshArgv a;
    static char cmd[8192];
    TermHost h = make(ID_A, "example.com", "root", 2222);
    TermHost j = make(ID_B, "jump.example.com", "ops", 22);

    /* Plain host. */
    CHECK(build(&h, NULL, 0, &a) == TERM_WIN_SSH_OK);
    CHECK(a.argc == 10 && a.argv[a.argc] == NULL);
    CHECK_STR(a.argv[0], kSsh);
    CHECK_STR(a.argv[1], "-F");
    CHECK_STR(a.argv[2], "NUL");
    CHECK_STR(a.argv[4], "UserKnownHostsFile=\"C:\\Users\\me\\AppData\\Local\\TMT Term\\known_hosts\"");
    CHECK_STR(a.argv[6], "StrictHostKeyChecking=ask");
    CHECK_STR(a.argv[7], "-p");
    CHECK_STR(a.argv[8], "2222");
    CHECK_STR(a.argv[9], "root@example.com");
    line(&a, cmd, sizeof cmd);
    CHECK_STR(cmd, "C:\\Windows\\System32\\OpenSSH\\ssh.exe -F NUL -o "
                   "\"UserKnownHostsFile=\\\"C:\\Users\\me\\AppData\\Local\\TMT Term\\known_hosts\\\"\" "
                   "-o StrictHostKeyChecking=ask -p 2222 root@example.com");

    /* No user: the destination is the host alone. */
    h.user[0] = '\0';
    CHECK(build(&h, NULL, 0, &a) == TERM_WIN_SSH_OK);
    CHECK_STR(a.argv[a.argc - 1], "example.com");
    h = make(ID_A, "example.com", "root", 2222);

    /* Key file: -i and IdentitiesOnly, a space in the path stays one argument. */
    h.auth = TERM_AUTH_KEY;
    snprintf(h.key_path, sizeof h.key_path, "%s", "C:\\Users\\me\\my keys\\id_ed25519");
    CHECK(build(&h, NULL, 0, &a) == TERM_WIN_SSH_OK);
    CHECK_STR(a.argv[7], "-i");
    CHECK_STR(a.argv[8], "C:\\Users\\me\\my keys\\id_ed25519");
    CHECK_STR(a.argv[10], "IdentitiesOnly=yes");

    /* SFTP subsystem. */
    CHECK(build(&h, NULL, 1, &a) == TERM_WIN_SSH_OK);
    CHECK_STR(a.argv[a.argc - 1], "sftp");
    CHECK_STR(a.argv[a.argc - 2], "root@example.com");
    CHECK_STR(a.argv[a.argc - 5], "-s");
    CHECK_STR(a.argv[a.argc - 6], "-T");
    CHECK_STR(a.argv[a.argc - 7], "ServerAliveInterval=15");
    h.auth = TERM_AUTH_PASSWORD;
    h.key_path[0] = '\0';

    /* Jump host: a ProxyCommand that runs the same ssh.exe with the same known_hosts. */
    j.auth = TERM_AUTH_KEY;
    snprintf(j.key_path, sizeof j.key_path, "%s", "C:\\keys\\jump key");
    CHECK(build(&h, &j, 0, &a) == TERM_WIN_SSH_OK);
    CHECK_STR(a.argv[7], "-o");
    CHECK_STR(a.argv[8],
              "ProxyCommand=C:\\Windows\\System32\\OpenSSH\\ssh.exe -F NUL -o "
              "\"UserKnownHostsFile=\\\"C:\\Users\\me\\AppData\\Local\\TMT Term\\known_hosts\\\"\" "
              "-o StrictHostKeyChecking=ask -i \"C:\\keys\\jump key\" -o IdentitiesOnly=yes "
              "-p 22 -W [%h]:%p ops@jump.example.com");
    CHECK_STR(a.argv[a.argc - 1], "root@example.com");

    /* Injection through the host or user: refused, never escaped. */
    {
        static const char *const bad_host[] = { "-oProxyCommand=calc", "a b", "a\tb", "a\nb", "a\"b", "a'b", "" };
        for (size_t i = 0; i < sizeof bad_host / sizeof bad_host[0]; i++) {
            TermHost b = make(ID_A, bad_host[i], "root", 22);
            CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
            CHECK(a.argc == 0);
        }
        TermHost b = make(ID_A, "example.com", "-oProxyCommand=calc", 22);
        CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
        b = make(ID_A, "example.com", "ro\"ot", 22);
        CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
        b = make(ID_A, "example.com", "root", 0);
        CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
        b = make("short-id", "example.com", "root", 22);
        CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
    }

    /* Paths: '%', quotes, control characters, a leading '-', "${", "\\\\" and a trailing '\\'. */
    {
        static const char *const bad_path[] = { "C:\\k\\%h", "C:\\k\\a\"b", "C:\\k\\a\nb", "-oProxyCommand=x",
                                                "C:\\k\\${HOME}", "\\\\server\\share\\k", "C:\\k\\", "" };
        for (size_t i = 0; i < sizeof bad_path / sizeof bad_path[0]; i++) {
            TermHost b = make(ID_A, "example.com", "root", 22);
            CHECK(!term_win_ssh_path_ok(bad_path[i]));
            b.auth = TERM_AUTH_KEY;
            snprintf(b.key_path, sizeof b.key_path, "%s", bad_path[i]);
            CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
            if (bad_path[i][0])
                CHECK(term_win_ssh_build(&h, NULL, kSsh, bad_path[i], 0, &a) == TERM_WIN_SSH_EHOST);
        }
        CHECK(term_win_ssh_path_ok("C:\\Users\\me (work)\\id_rsa"));
        CHECK(term_win_ssh_build(&h, NULL, "ssh.exe\" -oProxyCommand=calc \"", kKnown, 0, &a) == TERM_WIN_SSH_EHOST);
    }

    /* Jump host: shell and cmd metacharacters are refused. */
    {
        static const char *const bad[] = { "a&calc", "a|b", "a>b", "a<b", "a^b", "a%b", "a;b", "a`b", "a$b",
                                           "a(b", "a!b", "a'b", "a,b", "a=b", "a\\b", "a*b" };
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            TermHost b = make(ID_B, bad[i], "ops", 22);
            CHECK(build(&h, &b, 0, &a) == TERM_WIN_SSH_EJUMP);
            b = make(ID_B, "jump.example.com", bad[i], 22);
            CHECK(build(&h, &b, 0, &a) == TERM_WIN_SSH_EJUMP);
            CHECK(a.argc == 0);
        }
        TermHost b = make(ID_B, "jump.example.com", "ops", 22);
        b.auth = TERM_AUTH_KEY;
        snprintf(b.key_path, sizeof b.key_path, "%s", "C:\\keys\\a&calc");
        CHECK(build(&h, &b, 0, &a) == TERM_WIN_SSH_EJUMP);
        snprintf(b.key_path, sizeof b.key_path, "%s", "C:\\keys\\%USERNAME%");
        CHECK(build(&h, &b, 0, &a) == TERM_WIN_SSH_EJUMP);
        b.auth = TERM_AUTH_PASSWORD;
        b.key_path[0] = '\0';
        /* known_hosts or ssh.exe that cmd.exe would act on: fine without a jump, refused with one. */
        CHECK(term_win_ssh_build(&h, NULL, kSsh, "C:\\a&b\\known_hosts", 0, &a) == TERM_WIN_SSH_OK);
        CHECK(term_win_ssh_build(&h, &b, kSsh, "C:\\a&b\\known_hosts", 0, &a) == TERM_WIN_SSH_EJUMP);
        CHECK(term_win_ssh_build(&h, &b, "C:\\Program Files\\ssh.exe", kKnown, 0, &a) == TERM_WIN_SSH_EJUMP);
        /* The target's name is expanded as %h inside the ProxyCommand line cmd.exe runs: anything
         * cmd.exe would act on is refused in the target too, with or without a jump. */
        {
            static const char *const bad_target[] = { "a^b%COMSPEC%", "a&calc", "a|b", "a<b", "a>b", "a^b", "a%b",
                                                      "a(b", "a)b", "a!b", "a\"b", "a'b", "a`b", "a$b", "a;b",
                                                      "a,b", "a=b", "a\\b", "a/b", "a@b", "[::1]", "fe80::1%eth0",
                                                      "h\xC3\xA9", "-h" };
            static const char *const good_target[] = { "example.com", "EXAMPLE.com", "10.0.0.1", "::1",
                                                       "2001:db8::1", "my_host-2.lan", "a" };
            b = make(ID_B, "jump.example.com", "ops", 22);
            for (size_t i = 0; i < sizeof bad_target / sizeof bad_target[0]; i++) {
                TermHost t = make(ID_A, bad_target[i], "root", 22);
                CHECK(!term_win_host_name_ok(bad_target[i]));
                CHECK(build(&t, &b, 0, &a) == TERM_WIN_SSH_EHOST);
                CHECK(a.argc == 0);
                CHECK(build(&t, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
                CHECK(build(&t, &b, 1, &a) == TERM_WIN_SSH_EHOST);
            }
            for (size_t i = 0; i < sizeof good_target / sizeof good_target[0]; i++) {
                TermHost t = make(ID_A, good_target[i], "root", 22);
                CHECK(term_win_host_name_ok(good_target[i]));
                CHECK(build(&t, &b, 0, &a) == TERM_WIN_SSH_OK);
                CHECK(build(&t, NULL, 0, &a) == TERM_WIN_SSH_OK);
            }
            CHECK(!term_win_host_name_ok("") && !term_win_host_name_ok(NULL));
        }
        /* A jump that is the host itself is not a valid record. */
        b = h;
        snprintf(b.jump_id, sizeof b.jump_id, "%s", ID_A);
        CHECK(build(&b, NULL, 0, &a) == TERM_WIN_SSH_EHOST);
    }

    /* Server names as Windows file names. */
    {
        static const char *const good[] = { "a.txt", "My File (1).tar.gz", "console", "com", "COM10x", "\xC3\xA9t\xC3\xA9",
                                            "\xE1\xBB\x87", "\xF0\x9F\x98\x80.png", ".bashrc", "~", "~user", "a~b.txt",
                                            "file~", "~1x.txt", "backup~.tar", "v~2beta" };
        /* An 8.3 short name could open another local file through its alias. */
        static const char *const alias[] = { "PASSWO~1.KDB", "passwo~1.kdb", "PROGRA~1", "A~12.TXT", "~1", "~1.txt",
                                             "long name~3", "a~1.tar.gz", "x.y~2" };
        for (size_t i = 0; i < sizeof alias / sizeof alias[0]; i++)
            CHECK(!term_win_name_safe((const unsigned char *)alias[i], strlen(alias[i])));
        static const char *const bad[] = { "", ".", "..", "a/b", "a\\b", "C:evil", "a:b", "a*b", "a?b", "a\"b", "a<b",
                                           "a>b", "a|b", "a\tb", "a\x7F" "b", "trail.", "trail ", "CON", "con", "nul.txt",
                                           "NUL .txt", "COM1", "lpt9.log", "aux", "PRN", "\xFF" "abc", "\xC3", "\xC0\xAF",
                                           "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xE0\x80\xAF" };
        for (size_t i = 0; i < sizeof good / sizeof good[0]; i++)
            CHECK(term_win_name_safe((const unsigned char *)good[i], strlen(good[i])));
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
            CHECK(!term_win_name_safe((const unsigned char *)bad[i], strlen(bad[i])));
        CHECK(!term_win_name_safe((const unsigned char *)"a\0b", 3));
    }

    /* The SFTP requests that move an upload from its temporary name to the final one. */
    {
        static const unsigned char remove_a[] = { 0, 0, 0, 10, 13, 0, 0, 0, 7, 0, 0, 0, 1, 'a' };
        static const unsigned char rename_ab[] = { 0, 0, 0, 15, 18, 0, 0, 0, 8, 0, 0, 0, 1, 'a', 0, 0, 0, 1, 'b' };
        static const unsigned char version_ext[] = { 0, 0, 0, 46, 2, 0, 0, 0, 3,
            0, 0, 0, 24, 'p', 'o', 's', 'i', 'x', '-', 'r', 'e', 'n', 'a', 'm', 'e', '@', 'o', 'p', 'e', 'n', 's',
            's', 'h', '.', 'c', 'o', 'm', 0, 0, 0, 1, '1', 0, 0, 0, 1, 'x', 0, 0, 0, 0 };
        static const unsigned char version_plain[] = { 0, 0, 0, 5, 2, 0, 0, 0, 3 };
        unsigned char mem[128];
        SftpBuf b;
        sftp_buf_init(&b, mem, sizeof mem);
        CHECK(sftp_enc_remove(&b, 7, "a") == 1);
        CHECK(b.len == sizeof remove_a && memcmp(mem, remove_a, sizeof remove_a) == 0);
        sftp_buf_init(&b, mem, sizeof mem);
        CHECK(sftp_enc_rename(&b, 8, "a", "b", 0) == 1);
        CHECK(b.len == sizeof rename_ab && memcmp(mem, rename_ab, sizeof rename_ab) == 0);
        sftp_buf_init(&b, mem, sizeof mem);
        CHECK(sftp_enc_rename(&b, 9, "a", "b", 1) == 1);
        CHECK(b.len == 19 + 4 + 24 && mem[3] == 15 + 4 + 24 && mem[4] == 200 && mem[8] == 9 && mem[12] == 24);
        CHECK(memcmp(mem + 13, SFTP_EXT_POSIX_RENAME, 24) == 0 && memcmp(mem + 37, rename_ab + 9, 10) == 0);
        sftp_buf_init(&b, mem, sizeof mem);
        CHECK(sftp_enc_remove(&b, 1, "") == 0 && sftp_enc_rename(&b, 1, "a", "", 0) == 0 &&
              sftp_enc_rename(&b, 1, "", "b", 1) == 0 && b.len == 0);
        sftp_buf_init(&b, mem, 12);
        CHECK(sftp_enc_rename(&b, 1, "a", "b", 0) == 0 && b.len == 0 && b.overflow);

        CHECK(sftp_version_has_extension(version_ext, sizeof version_ext, SFTP_EXT_POSIX_RENAME) == 1);
        CHECK(sftp_version_has_extension(version_ext, sizeof version_ext, "x") == 1);
        CHECK(sftp_version_has_extension(version_ext, sizeof version_ext, "posix-rename") == 0);
        CHECK(sftp_version_has_extension(version_ext, sizeof version_ext, "1") == 0);   /* a value, not a name */
        CHECK(sftp_version_has_extension(version_plain, sizeof version_plain, SFTP_EXT_POSIX_RENAME) == 0);
        CHECK(sftp_version_has_extension(version_ext, 30, SFTP_EXT_POSIX_RENAME) == 0);   /* cut short */
        CHECK(sftp_version_has_extension(remove_a, sizeof remove_a, "a") == 0);           /* not a VERSION */
        CHECK(sftp_version_has_extension(NULL, 0, "a") == 0);
    }

    /* Saved secrets that no longer belong to a host after it was edited. */
    {
        const int both = TERM_WIN_STALE_PASSWORD | TERM_WIN_STALE_PASSPHRASE;
        TermHost o = make(ID_A, "example.com", "root", 22), n = o;
        CHECK(term_win_stale_secrets(&o, &n) == TERM_WIN_STALE_PASSPHRASE);   /* password auth, unchanged */
        snprintf(n.label, sizeof n.label, "%s", "renamed");
        snprintf(n.jump_id, sizeof n.jump_id, "%s", ID_B);
        CHECK(term_win_stale_secrets(&o, &n) == TERM_WIN_STALE_PASSPHRASE);
        n = o; snprintf(n.host, sizeof n.host, "%s", "other.example.com");
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; snprintf(n.host, sizeof n.host, "%s", "EXAMPLE.com");
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; snprintf(n.user, sizeof n.user, "%s", "admin");
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; n.user[0] = '\0';
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; n.port = 2222;
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; n.auth = TERM_AUTH_AGENT;
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; n.auth = TERM_AUTH_KEY;
        snprintf(n.key_path, sizeof n.key_path, "%s", "C:\\k\\id");
        CHECK(term_win_stale_secrets(&o, &n) == both);   /* a new key: no passphrase is its own yet */
        o = n;
        CHECK(term_win_stale_secrets(&o, &n) == TERM_WIN_STALE_PASSWORD);
        snprintf(n.key_path, sizeof n.key_path, "%s", "C:\\k\\other");
        CHECK(term_win_stale_secrets(&o, &n) == both);
        n = o; n.auth = TERM_AUTH_PASSWORD; n.key_path[0] = '\0';
        CHECK(term_win_stale_secrets(&o, &n) == TERM_WIN_STALE_PASSPHRASE);
        CHECK(term_win_stale_secrets(NULL, &n) == 0 && term_win_stale_secrets(&o, NULL) == 0);
    }
    return TEST_RESULT();
}
