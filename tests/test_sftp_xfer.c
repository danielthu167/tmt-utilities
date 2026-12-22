// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sftp_codec.h"
#include "sftp_xfer.h"
#include "test_util.h"
#include <string.h>

/* Asks for the next request and records it under id; returns 1 when one was due. */
static int send_next(SftpXfer *x, uint32_t id, uint64_t *off, uint32_t *len)
{
    uint64_t o = 0;
    uint32_t l = 0;
    if (!sftp_xfer_next(x, &o, &l))
        return 0;
    sftp_xfer_sent(x, id, o, l);
    if (off)
        *off = o;
    if (len)
        *len = l;
    return 1;
}

static void test_download_basic(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(send_next(&x, 1, &off, &len) && off == 0 && len == 32768);
    CHECK(send_next(&x, 2, &off, &len) && off == 32768 && len == 32768);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_owns(&x, 1) && sftp_xfer_owns(&x, 2));
    CHECK(sftp_xfer_data(&x, 1, 32768, &off, NULL) == 1 && off == 0);
    CHECK(send_next(&x, 3, &off, &len) && off == 65536 && len == 32768);
    CHECK(sftp_xfer_data(&x, 2, 32768, &off, NULL) == 1 && off == 32768);
    CHECK(send_next(&x, 4, &off, &len) && off == 98304 && len == 1696);
    CHECK(!sftp_xfer_finished(&x));
    CHECK(sftp_xfer_data(&x, 3, 32768, &off, NULL) == 1 && off == 65536);
    CHECK(sftp_xfer_data(&x, 4, 1696, &off, NULL) == 1 && off == 98304);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    CHECK(x.done == 100000);
    CHECK(x.peak == 2);
}

static void test_short_read(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 100000, 32768, 4);
    CHECK(send_next(&x, 1, &off, &len) && off == 0);
    CHECK(sftp_xfer_data(&x, 1, 1000, &off, NULL) == 1 && off == 0);
    CHECK(send_next(&x, 2, &off, &len) && off == 1000 && len == 31768);
    CHECK(send_next(&x, 3, &off, &len) && off == 32768 && len == 32768);
}

static void test_unknown_size(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, SFTP_XFER_SIZE_UNKNOWN, 32768, 4);
    for (uint32_t id = 1; id <= 4; id++)
        CHECK(send_next(&x, id, &off, &len) && off == (id - 1) * 32768ull && len == 32768);
    CHECK(sftp_xfer_data(&x, 1, 32768, &off, NULL) == 1 && off == 0);
    sftp_xfer_status(&x, 2, SFTP_FX_EOF);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    sftp_xfer_status(&x, 3, SFTP_FX_EOF);
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_status(&x, 4, SFTP_FX_EOF);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    CHECK(x.done == 32768);
}

static void test_file_shrank(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 100000, 32768, 4);
    for (uint32_t id = 1; id <= 4; id++)
        CHECK(send_next(&x, id, &off, &len));
    CHECK(sftp_xfer_data(&x, 1, 32768, &off, NULL) == 1);
    CHECK(sftp_xfer_data(&x, 2, 10, &off, NULL) == 1 && off == 32768);   /* short: rest asked again */
    sftp_xfer_status(&x, 3, SFTP_FX_EOF);
    sftp_xfer_status(&x, 4, SFTP_FX_EOF);
    CHECK(x.end == 65536);
    CHECK(send_next(&x, 5, &off, &len) && off == 32778 && len == 32758);
    sftp_xfer_status(&x, 5, SFTP_FX_EOF);
    CHECK(x.end == 32778);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    CHECK(x.done == 32778);
}

static void test_server_error(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 200000, 32768, 3);
    for (uint32_t id = 1; id <= 3; id++)
        CHECK(send_next(&x, id, &off, &len));
    sftp_xfer_status(&x, 1, SFTP_FX_PERMISSION_DENIED);
    CHECK(x.error == 3);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_data(&x, 2, 32768, &off, NULL);
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_status(&x, 3, SFTP_FX_EOF);
    CHECK(sftp_xfer_finished(&x));
    CHECK(!sftp_xfer_ok(&x));
    CHECK(x.error == 3);
}

static void test_protocol_errors(void)
{
    SftpXfer x;
    uint64_t off;
    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(send_next(&x, 1, NULL, NULL));
    CHECK(sftp_xfer_data(&x, 1, 32769, &off, NULL) == 0);
    CHECK(x.error == SFTP_XFER_EPROTO && x.stopped);

    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(send_next(&x, 1, NULL, NULL));
    CHECK(sftp_xfer_data(&x, 1, 0, &off, NULL) == 0);
    CHECK(x.error == SFTP_XFER_EPROTO);

    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(send_next(&x, 1, NULL, NULL));
    sftp_xfer_status(&x, 1, SFTP_FX_OK);
    CHECK(x.error == SFTP_XFER_EPROTO);
    CHECK(sftp_xfer_finished(&x) && !sftp_xfer_ok(&x));
}

static void test_write_len(void)
{
    SftpXfer x;
    uint64_t off;
    size_t n = 0;
    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(send_next(&x, 1, NULL, NULL));
    CHECK(sftp_xfer_data(&x, 1, 1000, &off, &n) == 1 && off == 0 && n == 1000);   /* short read: all of it */

    /* A request that asked past the end: only the bytes before the end are written. */
    sftp_xfer_init(&x, 0, 100, 32768, 2);
    sftp_xfer_sent(&x, 1, 0, 32768);
    CHECK(sftp_xfer_data(&x, 1, 200, &off, &n) == 1 && off == 0 && n == 100);
    CHECK(x.done == 100 && x.redo_count == 0);
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
}

static void test_owns(void)
{
    SftpXfer x;
    uint64_t off;
    sftp_xfer_init(&x, 0, 100000, 32768, 2);
    CHECK(!sftp_xfer_owns(&x, 7));
    CHECK(send_next(&x, 7, NULL, NULL));
    CHECK(sftp_xfer_owns(&x, 7));
    CHECK(!sftp_xfer_owns(&x, 8));
    CHECK(sftp_xfer_data(&x, 7, 32768, &off, NULL) == 1);
    CHECK(!sftp_xfer_owns(&x, 7));
}

static void test_upload(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 1, 3 * 32768, 32768, 4);
    for (uint32_t id = 1; id <= 3; id++)
        CHECK(send_next(&x, id, &off, &len));
    CHECK(!sftp_xfer_next(&x, &off, &len));
    sftp_xfer_status(&x, 3, SFTP_FX_OK);
    sftp_xfer_status(&x, 1, SFTP_FX_OK);
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_status(&x, 2, SFTP_FX_OK);
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    CHECK(x.done == 3 * 32768);

    sftp_xfer_init(&x, 1, 100000, 32768, 4);
    CHECK(send_next(&x, 1, NULL, NULL));
    sftp_xfer_status(&x, 1, SFTP_FX_FAILURE);
    CHECK(x.error == 4 && !sftp_xfer_ok(&x));

    sftp_xfer_init(&x, 1, 100000, 32768, 4);
    CHECK(send_next(&x, 1, NULL, NULL));
    CHECK(send_next(&x, 2, NULL, NULL));
    CHECK(sftp_xfer_next(&x, &off, &len) && off == 65536 && len == 32768);
    sftp_xfer_sent(&x, 3, 65536, 100);                 /* the local file is shorter than its size */
    CHECK(x.end == 65636);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    sftp_xfer_status(&x, 1, SFTP_FX_OK);
    sftp_xfer_status(&x, 2, SFTP_FX_OK);
    sftp_xfer_status(&x, 3, SFTP_FX_OK);
    CHECK(sftp_xfer_ok(&x) && x.done == 65636);

    sftp_xfer_init(&x, 1, 100000, 32768, 4);
    CHECK(send_next(&x, 1, NULL, NULL));
    sftp_xfer_end_at(&x, 32768);                       /* local read returned 0 */
    CHECK(!sftp_xfer_next(&x, &off, &len));
    sftp_xfer_status(&x, 1, SFTP_FX_OK);
    CHECK(sftp_xfer_ok(&x) && x.done == 32768);
}

static void test_zero_size(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 0, 32768, 64);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    sftp_xfer_init(&x, 1, 0, 32768, 64);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
}

static void test_cancel(void)
{
    SftpXfer x;
    uint64_t off;
    uint32_t len;
    sftp_xfer_init(&x, 0, 1000000, 32768, 8);
    CHECK(send_next(&x, 1, NULL, NULL));
    CHECK(send_next(&x, 2, NULL, NULL));
    sftp_xfer_cancel(&x);
    CHECK(!sftp_xfer_next(&x, &off, &len));
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_data(&x, 1, 32768, &off, NULL);
    CHECK(!sftp_xfer_finished(&x));
    sftp_xfer_status(&x, 2, SFTP_FX_EOF);
    CHECK(sftp_xfer_finished(&x));
    CHECK(!sftp_xfer_ok(&x) && x.cancelled == 1);
}

static uint32_t g_lcg = 0x2468ace1u;
static uint32_t lcg(void)
{
    g_lcg = g_lcg * 1103515245u + 12345u;
    return g_lcg >> 8;
}

static void test_shuffled(void)
{
    static SftpXfer x;
    const uint64_t size = 10u * 1024u * 1024u;
    uint32_t ids[SFTP_XFER_DEPTH];
    int n = 0;
    uint32_t next_id = 1;
    sftp_xfer_init(&x, 0, size, SFTP_XFER_CHUNK, SFTP_XFER_DEPTH);
    for (int guard = 0; guard < 100000 && !sftp_xfer_finished(&x); guard++) {
        while (send_next(&x, next_id, NULL, NULL))
            ids[n++] = next_id++;
        CHECK(x.outstanding <= SFTP_XFER_DEPTH);
        if (n == 0)
            break;
        int pick = (int)(lcg() % (uint32_t)n);
        uint64_t off;
        CHECK(sftp_xfer_data(&x, ids[pick], SFTP_XFER_CHUNK, &off, NULL) == 1);
        ids[pick] = ids[--n];
    }
    CHECK(sftp_xfer_finished(&x) && sftp_xfer_ok(&x));
    CHECK(x.peak == SFTP_XFER_DEPTH);
    CHECK(x.done == size);
}

int main(void)
{
    test_download_basic();
    test_short_read();
    test_unknown_size();
    test_file_shrank();
    test_server_error();
    test_protocol_errors();
    test_write_len();
    test_owns();
    test_upload();
    test_zero_size();
    test_cancel();
    test_shuffled();
    return TEST_RESULT();
}
