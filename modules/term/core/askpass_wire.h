// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_ASKPASS_WIRE_H
#define TMT_TERM_ASKPASS_WIRE_H

/* askpass_wire.h — framing shared by tmt-term-askpass and the app.
 * Request: token "\n", u32 LE prompt length, prompt bytes (<= ASKPASS_WIRE_MAX).
 * Reply:   u8 ok, u32 LE answer length (<= ASKPASS_WIRE_MAX), answer bytes. */

#include <stddef.h>
#include <stdint.h>

enum { ASKPASS_WIRE_MAX = 4096, ASKPASS_WIRE_REPLY_HDR = 5 };

void     askpass_wire_put_u32le(unsigned char out[4], uint32_t v);
uint32_t askpass_wire_get_u32le(const unsigned char in[4]);
int      askpass_wire_len_ok(uint32_t len);                 /* 1 when len <= ASKPASS_WIRE_MAX */
/* 1 when got[0..got_len) equals the NUL-terminated expected; time depends only on strlen(expected). */
int      askpass_wire_token_equal(const char *expected, const char *got, size_t got_len);
/* Writes the 5-byte reply header; ok=0 forces len 0. */
void     askpass_wire_reply_header(unsigned char out[ASKPASS_WIRE_REPLY_HDR], int ok, uint32_t len);
/* Parses the length-prefixed frame that follows the token line, from the n bytes received so far.
 * 1: complete (*body points into buf, *body_len set); 0: need more bytes (truncated so far);
 * -1: declared length > ASKPASS_WIRE_MAX. body and body_len are set only on 1. */
int      askpass_wire_parse_frame(const unsigned char *buf, size_t n,
                                  const unsigned char **body, uint32_t *body_len);

#endif /* TMT_TERM_ASKPASS_WIRE_H */
