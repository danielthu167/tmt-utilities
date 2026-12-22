// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "askpass_wire.h"
#include <string.h>

void askpass_wire_put_u32le(unsigned char out[4], uint32_t v)
{
    out[0] = (unsigned char)(v & 0xff);
    out[1] = (unsigned char)((v >> 8) & 0xff);
    out[2] = (unsigned char)((v >> 16) & 0xff);
    out[3] = (unsigned char)((v >> 24) & 0xff);
}

uint32_t askpass_wire_get_u32le(const unsigned char in[4])
{
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

int askpass_wire_len_ok(uint32_t len) { return len <= ASKPASS_WIRE_MAX; }

int askpass_wire_token_equal(const char *expected, const char *got, size_t got_len)
{
    size_t n = strlen(expected);
    unsigned char diff = (unsigned char)(got_len != n);
    for (size_t i = 0; i < n; i++)
        diff |= (unsigned char)(expected[i] ^ (i < got_len ? got[i] : 0));
    return diff == 0;
}

void askpass_wire_reply_header(unsigned char out[ASKPASS_WIRE_REPLY_HDR], int ok, uint32_t len)
{
    out[0] = ok ? 1 : 0;
    askpass_wire_put_u32le(out + 1, ok ? len : 0);
}

int askpass_wire_parse_frame(const unsigned char *buf, size_t n,
                             const unsigned char **body, uint32_t *body_len)
{
    if (n < 4)
        return 0;
    uint32_t len = askpass_wire_get_u32le(buf);
    if (!askpass_wire_len_ok(len))
        return -1;
    if (n - 4 < len)
        return 0;
    *body = buf + 4;
    *body_len = len;
    return 1;
}
