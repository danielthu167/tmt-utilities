// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "whoami.h"

#include <stdio.h>
#include <string.h>

#define MAX_DEPTH 16

typedef struct {
    const char *p;
    const char *end;
} Cursor;

static void skip_ws(Cursor *c)
{
    while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r'))
        c->p++;
}

static int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static int read_hex4(Cursor *c, unsigned *out)
{
    unsigned value = 0;
    int i;

    if (c->end - c->p < 4)
        return -1;
    for (i = 0; i < 4; i++) {
        int h = hex_value(c->p[i]);
        if (h < 0)
            return -1;
        value = value * 16 + (unsigned)h;
    }
    c->p += 4;
    *out = value;
    return 0;
}

/* Bounded output; `full` latches once a sequence did not fit, so nothing is
 * appended after a cut. out == NULL discards. */
typedef struct {
    char *out;
    size_t size;
    size_t used;
    int full;
} Sink;

static void sink_put(Sink *s, const char *bytes, size_t n)
{
    if (!s->out || s->full)
        return;
    if (s->used + n + 1 > s->size) {
        s->full = 1;
        return;
    }
    memcpy(s->out + s->used, bytes, n);
    s->used += n;
    s->out[s->used] = '\0';
}

static void sink_put_codepoint(Sink *s, unsigned cp)
{
    char b[4];

    if (cp < 0x20 || cp == 0x7F) {
        b[0] = ' ';
        sink_put(s, b, 1);
    } else if (cp < 0x80) {
        b[0] = (char)cp;
        sink_put(s, b, 1);
    } else if (cp < 0x800) {
        b[0] = (char)(0xC0 | (cp >> 6));
        b[1] = (char)(0x80 | (cp & 0x3F));
        sink_put(s, b, 2);
    } else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | (cp >> 12));
        b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        sink_put(s, b, 3);
    } else {
        b[0] = (char)(0xF0 | (cp >> 18));
        b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[3] = (char)(0x80 | (cp & 0x3F));
        sink_put(s, b, 4);
    }
}

/* Length of the UTF-8 sequence starting at p (bounded by end), 0 if invalid. */
static size_t utf8_sequence(const char *p, const char *end)
{
    unsigned char lead = (unsigned char)*p;
    size_t n, i;

    if (lead < 0x80)
        return 1;
    if (lead >= 0xC2 && lead <= 0xDF)
        n = 2;
    else if (lead >= 0xE0 && lead <= 0xEF)
        n = 3;
    else if (lead >= 0xF0 && lead <= 0xF4)
        n = 4;
    else
        return 0;
    if ((size_t)(end - p) < n)
        return 0;
    for (i = 1; i < n; i++) {
        if (((unsigned char)p[i] & 0xC0) != 0x80)
            return 0;
    }
    return n;
}

/* Cursor on the opening quote. out may be NULL (skip). */
static int parse_string(Cursor *c, char *out, size_t size)
{
    Sink sink;

    sink.out = out;
    sink.size = size;
    sink.used = 0;
    sink.full = 0;
    if (out && size > 0)
        out[0] = '\0';
    if (c->p >= c->end || *c->p != '"')
        return -1;
    c->p++;
    while (c->p < c->end) {
        char ch = *c->p;
        if (ch == '"') {
            c->p++;
            return 0;
        }
        if ((unsigned char)ch < 0x20)
            return -1;
        if (ch == '\\') {
            unsigned cp;
            if (++c->p >= c->end)
                return -1;
            ch = *c->p++;
            switch (ch) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': case 'f': case 'n': case 'r': case 't': cp = ' '; break;
            case 'u':
                if (read_hex4(c, &cp) != 0)
                    return -1;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned low;
                    if (c->end - c->p < 2 || c->p[0] != '\\' || c->p[1] != 'u')
                        return -1;
                    c->p += 2;
                    if (read_hex4(c, &low) != 0 || low < 0xDC00 || low > 0xDFFF)
                        return -1;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return -1;
                }
                break;
            default:
                return -1;
            }
            sink_put_codepoint(&sink, cp);
        } else {
            size_t n = utf8_sequence(c->p, c->end);
            if (n == 0)
                return -1;
            if (n == 1 && ch == 0x7F)
                sink_put(&sink, " ", 1);
            else
                sink_put(&sink, c->p, n);
            c->p += n;
        }
    }
    return -1;   /* unterminated */
}

static int skip_value(Cursor *c, int depth);

/* Cursor after '{' or '['. Skips members up to and including the closer. */
static int skip_container(Cursor *c, char closer, int depth)
{
    if (depth >= MAX_DEPTH)
        return -1;
    skip_ws(c);
    if (c->p < c->end && *c->p == closer) {
        c->p++;
        return 0;
    }
    for (;;) {
        skip_ws(c);
        if (closer == '}') {
            if (parse_string(c, NULL, 0) != 0)
                return -1;
            skip_ws(c);
            if (c->p >= c->end || *c->p != ':')
                return -1;
            c->p++;
        }
        if (skip_value(c, depth + 1) != 0)
            return -1;
        skip_ws(c);
        if (c->p >= c->end)
            return -1;
        if (*c->p == ',') {
            c->p++;
            continue;
        }
        if (*c->p == closer) {
            c->p++;
            return 0;
        }
        return -1;
    }
}

static int skip_value(Cursor *c, int depth)
{
    const char *start;

    skip_ws(c);
    if (c->p >= c->end)
        return -1;
    switch (*c->p) {
    case '"':
        return parse_string(c, NULL, 0);
    case '{':
        c->p++;
        return skip_container(c, '}', depth);
    case '[':
        c->p++;
        return skip_container(c, ']', depth);
    default:
        break;
    }
    /* Number or literal: a run of token characters. */
    start = c->p;
    while (c->p < c->end) {
        char ch = *c->p;
        int token = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                    ch == '-' || ch == '+' || ch == '.';
        if (!token)
            break;
        c->p++;
    }
    return c->p > start ? 0 : -1;
}

typedef struct {
    const char *key;
    char *out;
    size_t size;
} Field;

/* Cursor after '{'. Copies the string members named in `fields`; `geo` (may be
 * NULL) receives the "geo" member when it is an object. */
static int parse_object(Cursor *c, const Field *fields, size_t field_count, const Field *geo_fields,
                        size_t geo_count, int depth)
{
    skip_ws(c);
    if (c->p < c->end && *c->p == '}') {
        c->p++;
        return 0;
    }
    for (;;) {
        char key[24];
        size_t i;
        int handled = 0;

        skip_ws(c);
        if (parse_string(c, key, sizeof(key)) != 0)
            return -1;
        skip_ws(c);
        if (c->p >= c->end || *c->p != ':')
            return -1;
        c->p++;
        skip_ws(c);
        if (c->p >= c->end)
            return -1;

        if (*c->p == '"') {
            for (i = 0; i < field_count; i++) {
                if (strcmp(key, fields[i].key) == 0) {
                    if (parse_string(c, fields[i].out, fields[i].size) != 0)
                        return -1;
                    handled = 1;
                    break;
                }
            }
        } else if (*c->p == '{' && geo_fields && strcmp(key, "geo") == 0) {
            c->p++;
            if (parse_object(c, geo_fields, geo_count, NULL, 0, depth + 1) != 0)
                return -1;
            handled = 1;
        }
        if (!handled && skip_value(c, depth + 1) != 0)
            return -1;

        skip_ws(c);
        if (c->p >= c->end)
            return -1;
        if (*c->p == ',') {
            c->p++;
            continue;
        }
        if (*c->p == '}') {
            c->p++;
            return 0;
        }
        return -1;
    }
}

static int valid_ip(const char *ip)
{
    size_t i;

    if (ip[0] == '\0')
        return 0;
    for (i = 0; ip[i]; i++) {
        if (hex_value(ip[i]) < 0 && ip[i] != '.' && ip[i] != ':')
            return 0;
    }
    return 1;
}

static int valid_country(const char *code)
{
    return ((code[0] >= 'A' && code[0] <= 'Z') || (code[0] >= 'a' && code[0] <= 'z')) &&
           ((code[1] >= 'A' && code[1] <= 'Z') || (code[1] >= 'a' && code[1] <= 'z')) && code[2] == '\0';
}

int pulse_whoami_parse(const char *json, size_t len, PulseWhoami *out)
{
    Cursor c;
    char country[8];
    Field top[1];
    Field geo[3];
    int rc;

    if (!out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (!json || len == 0 || len > PULSE_WHOAMI_MAX_BODY)
        return -1;

    country[0] = '\0';
    top[0].key = "ip";
    top[0].out = out->ip;
    top[0].size = sizeof(out->ip);
    geo[0].key = "countryCode";
    geo[0].out = country;
    geo[0].size = sizeof(country);
    geo[1].key = "city";
    geo[1].out = out->city;
    geo[1].size = sizeof(out->city);
    geo[2].key = "asName";
    geo[2].out = out->isp;
    geo[2].size = sizeof(out->isp);

    c.p = json;
    c.end = json + len;
    skip_ws(&c);
    if (c.p >= c.end || *c.p != '{') {
        return -1;
    }
    c.p++;
    rc = parse_object(&c, top, 1, geo, 3, 0);
    if (rc == 0) {
        skip_ws(&c);
        if (c.p != c.end)
            rc = -1;
    }
    if (rc != 0 || !valid_ip(out->ip)) {
        memset(out, 0, sizeof(*out));
        return -1;
    }
    if (valid_country(country)) {
        out->country[0] = (char)(country[0] >= 'a' ? country[0] - 'a' + 'A' : country[0]);
        out->country[1] = (char)(country[1] >= 'a' ? country[1] - 'a' + 'A' : country[1]);
        out->country[2] = '\0';
    }
    return 0;
}

void pulse_whoami_location(const PulseWhoami *who, char *out, size_t out_size)
{
    char place[80];

    if (!out || out_size == 0)
        return;
    out[0] = '\0';
    if (!who)
        return;
    if (who->city[0] && who->country[0])
        snprintf(place, sizeof(place), "%s, %s", who->city, who->country);
    else
        snprintf(place, sizeof(place), "%s", who->city[0] ? who->city : who->country);
    if (place[0] && who->isp[0])
        snprintf(out, out_size, "%s \xC2\xB7 %s", place, who->isp);
    else
        snprintf(out, out_size, "%s", place[0] ? place : who->isp);
}

int pulse_whoami_cache_fresh(uint64_t fetched_ms, uint64_t now_ms)
{
    return now_ms >= fetched_ms && now_ms - fetched_ms < (uint64_t)PULSE_WHOAMI_CACHE_SEC * 1000u;
}
