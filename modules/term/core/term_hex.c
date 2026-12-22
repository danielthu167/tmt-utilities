// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_hex.h"

static const char HEX_DIGITS[] = "0123456789ABCDEF";

static int hex_digit_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int term_hex_format(const unsigned char *data, size_t n, char *out, size_t out_len)
{
    size_t need = (n == 0) ? 0 : (n * 3 - 1);
    size_t i;
    size_t pos = 0;

    if (need + 1 > out_len) {
        return -1;
    }

    for (i = 0; i < n; i++) {
        if (i > 0) {
            out[pos++] = ' ';
        }
        out[pos++] = HEX_DIGITS[(data[i] >> 4) & 0x0F];
        out[pos++] = HEX_DIGITS[data[i] & 0x0F];
    }
    out[pos] = '\0';
    return (int)pos;
}

int term_hex_mixed(const unsigned char *data, size_t n, char *out, size_t out_len)
{
    size_t need = 0;
    size_t i;
    size_t pos = 0;

    for (i = 0; i < n; i++) {
        need += (data[i] >= 0x20 && data[i] <= 0x7E) ? 1 : 4;
    }
    if (need + 1 > out_len) {
        return -1;
    }

    for (i = 0; i < n; i++) {
        unsigned char b = data[i];
        if (b >= 0x20 && b <= 0x7E) {
            out[pos++] = (char)b;
        } else {
            out[pos++] = '<';
            out[pos++] = HEX_DIGITS[(b >> 4) & 0x0F];
            out[pos++] = HEX_DIGITS[b & 0x0F];
            out[pos++] = '>';
        }
    }
    out[pos] = '\0';
    return (int)pos;
}

int term_hex_parse(const char *text, unsigned char *out, size_t out_len)
{
    size_t out_count = 0;
    int have_high = 0;
    unsigned char high = 0;
    size_t i = 0;

    while (text[i] != '\0') {
        char c = text[i];

        if (c == ' ' || c == ',' || c == ':') {
            i++;
            continue;
        }
        if (c == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
            i += 2;
            continue;
        }

        {
            int v = hex_digit_value(c);
            if (v < 0) {
                return -1;
            }
            if (!have_high) {
                high = (unsigned char)v;
                have_high = 1;
            } else {
                unsigned char byte = (unsigned char)((high << 4) | (unsigned char)v);
                have_high = 0;
                if (out_count >= out_len) {
                    return -1;
                }
                out[out_count++] = byte;
            }
        }
        i++;
    }

    if (have_high) {
        return -1;
    }
    return (int)out_count;
}
