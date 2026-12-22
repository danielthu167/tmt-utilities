// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_codec.h"
#include "sftp_path.h"
#include "test_util.h"
#include <string.h>

static int safe(const char *s) { return sftp_name_safe((const unsigned char *)s, strlen(s)); }

static void test_name_safe(void)
{
    char x[257];
    CHECK(safe("a"));
    CHECK(safe("..."));
    CHECK(safe(".hidden"));
    memset(x, 'x', 255);
    x[255] = '\0';
    CHECK(safe(x));
    CHECK(safe("Vi\xe1\xbb\x87t Nam.txt"));

    CHECK(!safe(""));
    CHECK(!safe("."));
    CHECK(!safe(".."));
    CHECK(!safe("a/b"));
    CHECK(!safe("../x"));
    CHECK(!sftp_name_safe((const unsigned char *)"a\0b", 3));
    memset(x, 'x', 256);
    x[256] = '\0';
    CHECK(!safe(x));
}

static int join(const char *dir, const char *name, char *out, size_t out_len)
{
    return sftp_path_join(dir, (const unsigned char *)name, strlen(name), out, out_len);
}

static void test_join(void)
{
    char out[SFTP_MAX_PATH + 16];
    CHECK(join("/", "a", out, sizeof out) == 2);
    CHECK_STR(out, "/a");
    CHECK(join("/home/u", "f", out, sizeof out) == 9);
    CHECK_STR(out, "/home/u/f");
    CHECK(join("/home/u/", "f", out, sizeof out) == 9);
    CHECK_STR(out, "/home/u/f");
    CHECK(join("rel", "f", out, sizeof out) == 5);
    CHECK_STR(out, "rel/f");
    CHECK(join("", "f", out, sizeof out) == -1);
    CHECK(join("/", "..", out, sizeof out) == -1);

    static char dir[SFTP_MAX_PATH + 1];
    memset(dir, 'd', SFTP_MAX_PATH - 2);          /* "ddd…" + "/" + "ab" = 4097 bytes */
    dir[0] = '/';
    dir[SFTP_MAX_PATH - 2] = '\0';
    CHECK(join(dir, "ab", out, sizeof out) == -1);
    CHECK(join(dir, "a", out, sizeof out) == SFTP_MAX_PATH);

    char small[5];
    CHECK(join("/abc", "d", small, sizeof small) == -1);
    CHECK(join("/ab", "d", small, sizeof small) == -1);
    CHECK(join("/a", "d", small, sizeof small) == 4);
    CHECK_STR(small, "/a/d");
}

static void test_parent(void)
{
    char out[64];
    CHECK(sftp_path_parent("/a/b", out, sizeof out) == 2);
    CHECK_STR(out, "/a");
    CHECK(sftp_path_parent("/a/b/", out, sizeof out) == 2);
    CHECK_STR(out, "/a");
    CHECK(sftp_path_parent("/a", out, sizeof out) == 1);
    CHECK_STR(out, "/");
    CHECK(sftp_path_parent("/", out, sizeof out) == 1);
    CHECK_STR(out, "/");
    CHECK(sftp_path_parent("//", out, sizeof out) == 1);
    CHECK_STR(out, "/");
    CHECK(sftp_path_parent("rel/x", out, sizeof out) == -1);
    CHECK(sftp_path_parent("", out, sizeof out) == -1);
    char tiny[2];
    CHECK(sftp_path_parent("/abc/d", tiny, sizeof tiny) == -1);
}

int main(void)
{
    test_name_safe();
    test_join();
    test_parent();
    return TEST_RESULT();
}
