// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_codec.h"
#include "test_util.h"
#include <stdlib.h>
#include <string.h>

static int bytes_equal(const unsigned char *got, size_t got_len, const unsigned char *want, size_t want_len)
{
    if (got_len != want_len) {
        fprintf(stderr, "  length %zu, expected %zu\n", got_len, want_len);
        return 0;
    }
    for (size_t i = 0; i < want_len; i++) {
        if (got[i] != want[i]) {
            fprintf(stderr, "  byte %zu is %02X, expected %02X\n", i, got[i], want[i]);
            return 0;
        }
    }
    return 1;
}

#define CHECK_BYTES(buf, ...) do { \
    static const unsigned char want_[] = { __VA_ARGS__ }; \
    CHECK(bytes_equal((buf)->p, (buf)->len, want_, sizeof want_)); \
} while (0)

static void test_golden_requests(void)
{
    unsigned char mem[512];
    SftpBuf b;

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_init(&b) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x05, 0x01, 0x00, 0x00, 0x00, 0x03);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_path(&b, SFTP_FXP_REALPATH, 1, ".") == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x0A, 0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x2E);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_path(&b, SFTP_FXP_OPENDIR, 2, "/") == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x0A, 0x0B, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x2F);

    SftpAttrs a;
    memset(&a, 0, sizeof a);
    a.flags = SFTP_ATTR_PERMISSIONS;
    a.permissions = 0644;
    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_open(&b, 3, "a", SFTP_FXF_WRITE | SFTP_FXF_CREAT | SFTP_FXF_TRUNC, &a) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x16, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x61,
                0x00, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x01, 0xA4);

    a.permissions = 0755;
    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_mkdir(&b, 4, "d", &a) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x12, 0x0E, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x64,
                0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x01, 0xED);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_handle(&b, SFTP_FXP_CLOSE, 5, (const unsigned char *)"H", 1) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x0A, 0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x48);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_read(&b, 7, (const unsigned char *)"H1", 2, 0x0102030405060708ull, 32768) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x17, 0x05, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x02, 0x48, 0x31,
                0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x00, 0x00, 0x80, 0x00);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_write(&b, 9, (const unsigned char *)"H", 1, 5, (const unsigned char *)"xyz", 3) == 1);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x19, 0x06, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x01, 0x48,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x03, 0x78, 0x79, 0x7A);
    CHECK(sftp_write_packet_size(1, 3) == 29);
}

static void test_encoder_limits(void)
{
    unsigned char small[8];
    SftpBuf b;
    sftp_buf_init(&b, small, sizeof small);
    CHECK(sftp_enc_init(&b) == 0);
    CHECK(b.overflow == 1);
    CHECK(b.len == 0);

    static unsigned char mem[8192];
    static char path[4098];
    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_path(&b, SFTP_FXP_STAT, 1, "") == 0);
    memset(path, 'p', 4097);
    path[4097] = '\0';
    CHECK(sftp_enc_path(&b, SFTP_FXP_STAT, 1, path) == 0);
    path[4096] = '\0';
    CHECK(sftp_enc_path(&b, SFTP_FXP_STAT, 1, path) == 1);

    unsigned char handle[257];
    memset(handle, 'h', sizeof handle);
    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_handle(&b, SFTP_FXP_CLOSE, 1, handle, 257) == 0);
    CHECK(sftp_enc_handle(&b, SFTP_FXP_CLOSE, 1, handle, 256) == 1);
    CHECK(sftp_enc_path(&b, SFTP_FXP_OPEN, 1, "a") == 0);
    CHECK(sftp_enc_handle(&b, SFTP_FXP_READ, 1, handle, 1) == 0);

    sftp_buf_init(&b, mem, sizeof mem);
    CHECK(sftp_enc_init(&b) == 1);
    CHECK(sftp_enc_handle(&b, SFTP_FXP_CLOSE, 5, (const unsigned char *)"H", 1) == 1);
    CHECK(b.len == 9 + 14);
    CHECK(mem[9 + 4] == SFTP_FXP_CLOSE);
    sftp_buf_consume(&b, 9);
    CHECK(b.len == 14);
    CHECK_BYTES(&b, 0x00, 0x00, 0x00, 0x0A, 0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x48);
}

static void test_frame(void)
{
    unsigned char buf[64];
    size_t n = 0;
    memset(buf, 0, sizeof buf);
    for (size_t k = 0; k <= 3; k++)
        CHECK(sftp_frame(buf, k, &n) == 0);

    buf[3] = 10;
    CHECK(sftp_frame(buf, 4 + 9, &n) == 0);
    CHECK(sftp_frame(buf, 4 + 10, &n) == 1 && n == 14);

    buf[3] = 0;
    CHECK(sftp_frame(buf, 4, &n) == -1);

    buf[0] = 0x00; buf[1] = 0x04; buf[2] = 0x00; buf[3] = 0x00;   /* 262144 */
    CHECK(sftp_frame(buf, 4, &n) == 0);
    buf[3] = 0x01;                                                 /* 262145 */
    CHECK(sftp_frame(buf, 4, &n) == -1);

    CHECK(sftp_frame((const unsigned char *)"Last login: Mon", 15, &n) == -1);
    CHECK(sftp_frame((const unsigned char *)"Welcome to Ubuntu", 17, &n) == -1);

    unsigned char two[18] = { 0, 0, 0, 5, 2, 0, 0, 0, 3, 0, 0, 0, 5, 2, 0, 0, 0, 3 };
    CHECK(sftp_frame(two, sizeof two, &n) == 1 && n == 9);
}

/* ---- Replies ---- */

static const unsigned char g_version[] = {
    0x00, 0x00, 0x00, 0x0F, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x01, 0x31
};
static const unsigned char g_status[] = {
    0x00, 0x00, 0x00, 0x1C, 0x65, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x0B, 'E', 'n', 'd', ' ', 'o', 'f', ' ', 'f', 'i', 'l', 'e',
    0x00, 0x00, 0x00, 0x00
};
static const unsigned char g_status_short[] = {
    0x00, 0x00, 0x00, 0x09, 0x65, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x01
};
static const unsigned char g_handle[] = {
    0x00, 0x00, 0x00, 0x0B, 0x66, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x48, 0x31
};
static const unsigned char g_data[] = {
    0x00, 0x00, 0x00, 0x0C, 0x67, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x03, 0x61, 0x62, 0x63
};
static const unsigned char g_attrs[] = {
    0x00, 0x00, 0x00, 0x25, 0x69, 0x00, 0x00, 0x00, 0x09,
    0x00, 0x00, 0x00, 0x0F,                                     /* flags */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,             /* size 1024 */
    0x00, 0x00, 0x01, 0xF5, 0x00, 0x00, 0x00, 0x14,             /* uid 501 gid 20 */
    0x00, 0x00, 0x81, 0xA4,                                     /* 0100644 */
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02              /* atime 1 mtime 2 */
};
static const unsigned char g_name[] = {
    0x00, 0x00, 0x00, 0x4A, 0x68, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02,
    /* "a", longname "x", flags 0x05 size 5 perm 0100644 */
    0x00, 0x00, 0x00, 0x01, 'a', 0x00, 0x00, 0x00, 0x01, 'x',
    0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x81, 0xA4,
    /* "d", longname "", flags 0x8000000C perm 040755 atime 1 mtime 2, one extended pair k/v */
    0x00, 0x00, 0x00, 0x01, 'd', 0x00, 0x00, 0x00, 0x00,
    0x80, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x41, 0xED, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 'k', 0x00, 0x00, 0x00, 0x01, 'v'
};

static void test_golden_replies(void)
{
    SftpReply r;
    size_t n = 0;

    CHECK(sftp_frame(g_version, sizeof g_version, &n) == 1 && n == sizeof g_version);
    CHECK(sftp_parse(g_version, sizeof g_version, &r) == 0);
    CHECK(r.type == SFTP_FXP_VERSION && r.version == 3 && r.id == 0);

    CHECK(sftp_parse(g_status, sizeof g_status, &r) == 0);
    CHECK(r.type == SFTP_FXP_STATUS && r.id == 8 && r.status == SFTP_FX_EOF);
    CHECK(r.msg_len == 11 && memcmp(r.msg, "End of file", 11) == 0);

    CHECK(sftp_parse(g_status_short, sizeof g_status_short, &r) == 0);
    CHECK(r.type == SFTP_FXP_STATUS && r.id == 8 && r.status == 1 && r.msg_len == 0);

    CHECK(sftp_parse(g_handle, sizeof g_handle, &r) == 0);
    CHECK(r.type == SFTP_FXP_HANDLE && r.id == 3 && r.handle_len == 2 && memcmp(r.handle, "H1", 2) == 0);

    CHECK(sftp_parse(g_data, sizeof g_data, &r) == 0);
    CHECK(r.type == SFTP_FXP_DATA && r.id == 7 && r.data_len == 3 && memcmp(r.data, "abc", 3) == 0);
    CHECK(r.data == g_data + 13);

    CHECK(sftp_parse(g_attrs, sizeof g_attrs, &r) == 0);
    CHECK(r.type == SFTP_FXP_ATTRS && r.id == 9 && r.attrs.flags == 0x0F);
    CHECK(r.attrs.size == 1024 && r.attrs.uid == 501 && r.attrs.gid == 20);
    CHECK(r.attrs.permissions == 0100644 && r.attrs.atime == 1 && r.attrs.mtime == 2);

    CHECK(sftp_parse(g_name, sizeof g_name, &r) == 0);
    CHECK(r.type == SFTP_FXP_NAME && r.id == 2 && r.count == 2);
    SftpNameIter it;
    SftpName e;
    sftp_name_begin(&it, &r);
    CHECK(sftp_name_next(&it, &e) == 1);
    CHECK(e.name_len == 1 && e.name[0] == 'a');
    CHECK(sftp_attrs_kind(&e.attrs) == SFTP_KIND_FILE && e.attrs.size == 5);
    CHECK(sftp_name_next(&it, &e) == 1);
    CHECK(e.name_len == 1 && e.name[0] == 'd');
    CHECK(sftp_attrs_kind(&e.attrs) == SFTP_KIND_DIR && e.attrs.mtime == 2);
    CHECK((e.attrs.flags & SFTP_ATTR_EXTENDED) != 0);
    CHECK(sftp_name_next(&it, &e) == 0);

    SftpAttrs a;
    memset(&a, 0, sizeof a);
    a.flags = SFTP_ATTR_PERMISSIONS;
    a.permissions = 040755;
    CHECK(sftp_attrs_kind(&a) == SFTP_KIND_DIR);
    a.permissions = 0100644;
    CHECK(sftp_attrs_kind(&a) == SFTP_KIND_FILE);
    a.permissions = 0120777;
    CHECK(sftp_attrs_kind(&a) == SFTP_KIND_LINK);
    a.permissions = 0060644;
    CHECK(sftp_attrs_kind(&a) == SFTP_KIND_OTHER);
    a.flags = 0;
    CHECK(sftp_attrs_kind(&a) == SFTP_KIND_UNKNOWN);
}

/* Every prefix of the body, re-framed with a matching length field, must be rejected unless the
 * cut falls exactly after an optional part. */
static void check_prefixes(const unsigned char *pkt, size_t pkt_len, const size_t *ok_k, size_t ok_count)
{
    unsigned char buf[128];
    size_t body = pkt_len - 4;
    for (size_t k = 1; k < body; k++) {
        buf[0] = 0; buf[1] = 0; buf[2] = (unsigned char)(k >> 8); buf[3] = (unsigned char)k;
        memcpy(buf + 4, pkt + 4, k);
        int want = -1;
        for (size_t i = 0; i < ok_count; i++)
            if (ok_k[i] == k)
                want = 0;
        SftpReply r;
        int got = sftp_parse(buf, 4 + k, &r);
        if (got != want)
            fprintf(stderr, "  type %u prefix %zu: got %d\n", pkt[4], k, got);
        CHECK(got == want);
    }
}

static void test_truncation(void)
{
    static const size_t version_ok[] = { 5 };
    static const size_t status_ok[] = { 9, 24 };
    check_prefixes(g_version, sizeof g_version, version_ok, 1);
    check_prefixes(g_status, sizeof g_status, status_ok, 2);
    check_prefixes(g_status_short, sizeof g_status_short, NULL, 0);
    check_prefixes(g_handle, sizeof g_handle, NULL, 0);
    check_prefixes(g_data, sizeof g_data, NULL, 0);
    check_prefixes(g_attrs, sizeof g_attrs, NULL, 0);
    check_prefixes(g_name, sizeof g_name, NULL, 0);
    SftpReply r;
    CHECK(sftp_parse(g_handle, 4, &r) == -1);
}

static void test_oversized_and_bogus(void)
{
    SftpReply r;
    static unsigned char big[4 + 9 + 4 + 257];
    memset(big, 'h', sizeof big);
    size_t body = sizeof big - 4;
    big[0] = 0; big[1] = 0; big[2] = (unsigned char)(body >> 8); big[3] = (unsigned char)body;
    big[4] = SFTP_FXP_HANDLE;
    big[5] = 0; big[6] = 0; big[7] = 0; big[8] = 1;
    big[9] = 0; big[10] = 0; big[11] = 0x01; big[12] = 0x01;          /* handle length 257 */
    CHECK(sftp_parse(big, sizeof big, &r) == -1);

    unsigned char data[] = { 0, 0, 0, 0x0C, 0x67, 0, 0, 0, 7, 0xFF, 0xFF, 0xFF, 0xFF, 'a', 'b', 'c' };
    CHECK(sftp_parse(data, sizeof data, &r) == -1);

    unsigned char name[] = { 0, 0, 0, 0x0C, 0x68, 0, 0, 0, 2, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0 };
    CHECK(sftp_parse(name, sizeof name, &r) == -1);

    unsigned char attrs[] = { 0, 0, 0, 0x11, 0x69, 0, 0, 0, 9, 0x80, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF,
                              0, 0, 0, 0 };
    CHECK(sftp_parse(attrs, sizeof attrs, &r) == -1);

    unsigned char version[] = { 0, 0, 0, 0x0A, 0x02, 0, 0, 0, 3, 0, 0, 0, 1, 'a' };
    CHECK(sftp_parse(version, sizeof version, &r) == -1);

    unsigned char other[] = { 0, 0, 0, 0x09, 200, 0, 0, 0, 1, 0, 0, 0, 0 };
    CHECK(sftp_parse(other, sizeof other, &r) == -1);
    other[4] = 201;
    CHECK(sftp_parse(other, sizeof other, &r) == -1);
    other[4] = 250;
    CHECK(sftp_parse(other, sizeof other, &r) == -1);

    unsigned char extra[] = { 0, 0, 0, 0x0E, 0x66, 0, 0, 0, 3, 0, 0, 0, 2, 'H', '1', 1, 2, 3 };
    CHECK(sftp_parse(extra, sizeof extra, &r) == 0);
    CHECK(r.handle_len == 2);
}

static uint32_t g_lcg;
static uint32_t lcg(void)
{
    g_lcg = g_lcg * 1103515245u + 12345u;
    return g_lcg >> 8;
}

static void test_garbage(void)
{
    static unsigned char buf[4 + 600];
    static const unsigned char types[] = { 2, 101, 102, 103, 104, 105 };
    g_lcg = 0x12345678u;
    int parsed = 0;
    for (int i = 0; i < 20000; i++) {
        size_t n = lcg() % 601;
        for (size_t j = 0; j < n; j++)
            buf[j] = (unsigned char)lcg();
        if ((i & 1) && n > 4) {
            size_t body = n - 4;
            buf[0] = 0; buf[1] = 0; buf[2] = (unsigned char)(body >> 8); buf[3] = (unsigned char)body;
            buf[4] = types[lcg() % sizeof types];
            if (buf[4] == SFTP_FXP_NAME && n > 12) {           /* small counts reach the entry loop */
                buf[9] = 0; buf[10] = 0; buf[11] = 0; buf[12] = (unsigned char)(lcg() % 4);
            }
        }
        size_t pkt_len = 0;
        int f = sftp_frame(buf, n, &pkt_len);
        CHECK(f == -1 || f == 0 || f == 1);
        if (f != 1)
            continue;
        CHECK(pkt_len <= n);
        SftpReply r;
        int p = sftp_parse(buf, pkt_len, &r);
        CHECK(p == 0 || p == -1);
        if (p != 0)
            continue;
        parsed++;
        if (r.type == SFTP_FXP_NAME) {
            SftpNameIter it;
            SftpName e;
            uint32_t seen = 0;
            sftp_name_begin(&it, &r);
            while (sftp_name_next(&it, &e)) {
                CHECK(e.name >= buf && e.name + e.name_len <= buf + pkt_len);
                seen++;
            }
            CHECK(seen == r.count);
        }
    }
    CHECK(parsed > 0);
}

int main(void)
{
    test_golden_requests();
    test_encoder_limits();
    test_frame();
    test_golden_replies();
    test_truncation();
    test_oversized_and_bogus();
    test_garbage();
    return TEST_RESULT();
}
