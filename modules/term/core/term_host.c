// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_host.h"

#include <string.h>

static const unsigned char k_magic[4] = { 'T', 'M', 'H', '1' };

/* True when c is a control char or space (<= 0x20, 0x7F). */
static int is_control_or_space(unsigned char c)
{
    return c <= 0x20 || c == 0x7F;
}

static int field_clean(const char *s)
{
    size_t i;
    for (i = 0; s[i] != '\0'; i++) {
        if (is_control_or_space((unsigned char)s[i])) {
            return 0;
        }
    }
    if (s[0] == '-') {
        return 0;
    }
    return 1;
}

/* True when s is a well-formed id-shaped value: exactly 36 chars, no leading
 * '-', no char <= 0x20 or 0x7F. Used for both `id` and a non-empty `jump_id`. */
static int id_shape_valid(const char *s)
{
    if (strlen(s) != 36) {
        return 0;
    }
    return field_clean(s);
}

int term_host_valid(const TermHost *h)
{
    if (h->port < 1 || h->port > 65535) {
        return 0;
    }
    if (h->host[0] == '\0') {
        return 0;
    }
    if (!field_clean(h->host)) {
        return 0;
    }
    /* Empty user is allowed; otherwise same rules as host. */
    if (h->user[0] != '\0' && !field_clean(h->user)) {
        return 0;
    }
    if (h->id[0] == '\0' || !id_shape_valid(h->id)) {
        return 0;
    }
    if (h->jump_id[0] != '\0') {
        if (!id_shape_valid(h->jump_id)) {
            return 0;
        }
        if (strcmp(h->jump_id, h->id) == 0) {
            return 0;
        }
    }
    if (h->auth != TERM_AUTH_PASSWORD && h->auth != TERM_AUTH_KEY && h->auth != TERM_AUTH_AGENT) {
        return 0;
    }
    if (h->auth == TERM_AUTH_KEY && h->key_path[0] == '\0') {
        return 0;
    }
    return 1;
}

static int put_u16(unsigned char *out, size_t max, size_t *pos, unsigned int v)
{
    if (*pos + 2 > max) {
        return 0;
    }
    out[*pos] = (unsigned char)(v & 0xFF);
    out[*pos + 1] = (unsigned char)((v >> 8) & 0xFF);
    *pos += 2;
    return 1;
}

static int put_u32(unsigned char *out, size_t max, size_t *pos, unsigned long v)
{
    if (*pos + 4 > max) {
        return 0;
    }
    out[*pos] = (unsigned char)(v & 0xFF);
    out[*pos + 1] = (unsigned char)((v >> 8) & 0xFF);
    out[*pos + 2] = (unsigned char)((v >> 16) & 0xFF);
    out[*pos + 3] = (unsigned char)((v >> 24) & 0xFF);
    *pos += 4;
    return 1;
}

static int put_str(unsigned char *out, size_t max, size_t *pos, const char *s)
{
    size_t len = strlen(s);
    if (!put_u16(out, max, pos, (unsigned int)len)) {
        return 0;
    }
    if (*pos + len > max) {
        return 0;
    }
    memcpy(out + *pos, s, len);
    *pos += len;
    return 1;
}

size_t term_host_encode(const TermHost *hosts, int n, unsigned char *out, size_t max)
{
    size_t pos = 0;
    int i;

    if (n < 0) {
        return 0;
    }
    if (max < 4) {
        return 0;
    }
    memcpy(out, k_magic, 4);
    pos = 4;
    if (!put_u32(out, max, &pos, (unsigned long)n)) {
        return 0;
    }

    for (i = 0; i < n; i++) {
        const TermHost *h = &hosts[i];
        if (!term_host_valid(h)) {
            return 0;
        }
        if (!put_str(out, max, &pos, h->id)) return 0;
        if (!put_str(out, max, &pos, h->label)) return 0;
        if (!put_str(out, max, &pos, h->group)) return 0;
        if (!put_str(out, max, &pos, h->host)) return 0;
        if (!put_str(out, max, &pos, h->user)) return 0;
        if (!put_u16(out, max, &pos, (unsigned int)h->port)) return 0;
        if (pos + 1 > max) return 0;
        out[pos] = (unsigned char)h->auth;
        pos += 1;
        if (!put_str(out, max, &pos, h->key_path)) return 0;
        if (!put_str(out, max, &pos, h->jump_id)) return 0;
    }

    return pos;
}

static int get_u16(const unsigned char *in, size_t len, size_t *pos, unsigned int *v)
{
    if (*pos + 2 > len) {
        return 0;
    }
    *v = (unsigned int)in[*pos] | ((unsigned int)in[*pos + 1] << 8);
    *pos += 2;
    return 1;
}

static int get_u32(const unsigned char *in, size_t len, size_t *pos, unsigned long *v)
{
    if (*pos + 4 > len) {
        return 0;
    }
    *v = (unsigned long)in[*pos]
        | ((unsigned long)in[*pos + 1] << 8)
        | ((unsigned long)in[*pos + 2] << 16)
        | ((unsigned long)in[*pos + 3] << 24);
    *pos += 4;
    return 1;
}

/* Reads a length-prefixed string into a NUL-terminated, zero-filled field of
 * field_size bytes. Rejects when the string does not fit with room for the
 * NUL, or when the source is truncated. */
static int get_str(const unsigned char *in, size_t len, size_t *pos, char *field, size_t field_size)
{
    unsigned int str_len;
    if (!get_u16(in, len, pos, &str_len)) {
        return 0;
    }
    if (str_len >= field_size) {
        return 0;
    }
    if (*pos + str_len > len) {
        return 0;
    }
    memset(field, 0, field_size);
    memcpy(field, in + *pos, str_len);
    *pos += str_len;
    return 1;
}

int term_host_decode(const unsigned char *in, size_t len, TermHost *out, int max)
{
    size_t pos;
    unsigned long count;
    int i;

    if (len < 4 || memcmp(in, k_magic, 4) != 0) {
        return -1;
    }
    pos = 4;
    if (!get_u32(in, len, &pos, &count)) {
        return -1;
    }
    if (max < 0 || count > (unsigned long)max) {
        return -1;
    }

    for (i = 0; i < (int)count; i++) {
        TermHost *h = &out[i];
        unsigned int port;
        unsigned int auth;

        if (!get_str(in, len, &pos, h->id, sizeof(h->id))) return -1;
        if (!get_str(in, len, &pos, h->label, sizeof(h->label))) return -1;
        if (!get_str(in, len, &pos, h->group, sizeof(h->group))) return -1;
        if (!get_str(in, len, &pos, h->host, sizeof(h->host))) return -1;
        if (!get_str(in, len, &pos, h->user, sizeof(h->user))) return -1;
        if (!get_u16(in, len, &pos, &port)) return -1;
        h->port = (int)port;
        if (pos + 1 > len) return -1;
        auth = in[pos];
        pos += 1;
        if (auth > TERM_AUTH_AGENT) return -1;
        h->auth = (TermAuth)auth;
        if (!get_str(in, len, &pos, h->key_path, sizeof(h->key_path))) return -1;
        if (!get_str(in, len, &pos, h->jump_id, sizeof(h->jump_id))) return -1;
    }

    if (pos != len) {
        return -1;
    }

    return (int)count;
}
