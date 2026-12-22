// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TERM_HOST_H
#define TMT_TERM_HOST_H

#include <stddef.h>

/* term_host.h — SSH host model and a versioned binary codec.
 * The codec's output is opaque bytes: callers (e.g. the ObjC TermVault) encrypt
 * it before writing to disk and decrypt it before decoding.
 */

enum { TERM_HOST_STR = 128, TERM_HOST_PATH = 512 };

typedef enum { TERM_AUTH_PASSWORD, TERM_AUTH_KEY, TERM_AUTH_AGENT } TermAuth;

typedef struct TermHost {
    char id[37];    /* UUID string, also the Keychain account prefix */
    char label[TERM_HOST_STR];
    char group[TERM_HOST_STR];
    char host[TERM_HOST_STR];
    char user[TERM_HOST_STR];
    int port;       /* 1..65535 */
    TermAuth auth;
    char key_path[TERM_HOST_PATH];
    char jump_id[37]; /* "" = none */
} TermHost;

/* 1/0: port range, non-empty host, host/user have no control chars, whitespace
 * or leading '-', id is a non-empty 36-char string not starting with '-',
 * key auth requires a non-empty key_path. */
int term_host_valid(const TermHost *h);

/* Wire format: "TMH1" + u32 LE count, then per host (LE):
 * id, label, group, host, user as u16 length + bytes (no NUL); port as u16;
 * auth as u8; key_path, jump_id as u16 length + bytes.
 * Returns the number of bytes written, or 0 if max is too small or any host
 * fails term_host_valid. Never writes past max. */
size_t term_host_encode(const TermHost *hosts, int n, unsigned char *out, size_t max);

/* Decodes up to max hosts. Fields come back NUL-terminated and zero-filled.
 * Returns the host count, or -1 on bad magic, truncation, an oversized string,
 * an invalid auth value, count > max, or trailing bytes after the last host.
 * This is a pure codec: it does not call term_host_valid, so a decoded record
 * is not guaranteed valid. Callers that build ssh arguments from a decoded
 * TermHost must call term_host_valid first. */
int term_host_decode(const unsigned char *in, size_t len, TermHost *out, int max);

#endif
