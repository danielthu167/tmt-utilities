// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * TMT Pulse - public IP lookup: the response of the TMT server's
 * GET /api/v1/whoami, `{ "ip": "...", "geo": { "countryCode": "..", "city":
 * "..", "asName": "..", ... } | null }`, and the cache policy shared by every
 * OS. Pure C99, no OS headers, no allocation.
 */
#ifndef TMT_PULSE_WHOAMI_H
#define TMT_PULSE_WHOAMI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A fetched result is reused for this long (monotonic time). */
#define PULSE_WHOAMI_CACHE_SEC 300
/* Per-phase request timeout. */
#define PULSE_WHOAMI_TIMEOUT_MS 5000
/* A longer response body is refused. */
#define PULSE_WHOAMI_MAX_BODY 8192

#define PULSE_WHOAMI_HOST "smartconnect.tmtelectronic.com"
#define PULSE_WHOAMI_HOST_BETA "beta.smartconnect.tmtelectronic.com"
#define PULSE_WHOAMI_PATH "/api/v1/whoami"

typedef struct {
    char ip[46];       /* never empty after a successful parse */
    char country[4];   /* ISO 3166-1 alpha-2, "" when unknown */
    char city[64];     /* "" when unknown */
    char isp[96];      /* "" when unknown */
} PulseWhoami;

/* Parses `len` bytes of JSON (no NUL needed). Returns 0 and fills `out`, or
 * -1 (out zeroed) when the text is not a JSON object or "ip" is not a string
 * made of address characters (hex digits, '.', ':'). Unknown members are
 * skipped; a missing, null or malformed "geo" leaves the place empty. Text
 * that does not fit is cut at a UTF-8 boundary; control characters become
 * spaces. */
int pulse_whoami_parse(const char *json, size_t len, PulseWhoami *out);

/* "Hanoi, VN · Example ISP"; parts that are unknown are left out, "" when all
 * are. Always NUL-terminated (out_size > 0). */
void pulse_whoami_location(const PulseWhoami *who, char *out, size_t out_size);

/* 1 when a result fetched at fetched_ms is still fresh at now_ms (both from
 * the same monotonic clock, milliseconds). */
int pulse_whoami_cache_fresh(uint64_t fetched_ms, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
