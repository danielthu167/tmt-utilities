// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Rules for which kind a clip may be: what can be a Password, what can be a
 * Link, and which "Change Type" conversions are allowed. Pure C99, no
 * allocation, no OS headers.
 */
#ifndef TMT_CLIP_KIND_H
#define TMT_CLIP_KIND_H

#include "clip_types.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when the UTF-8 text can be a Password: non-empty, at most
 * CLIP_PASSWORD_MAX_CHARS characters (char_count, as counted by the caller),
 * no line break, no leading or trailing ASCII whitespace. */
int clip_kind_password_ok(const char *utf8, size_t len, uint32_t char_count);

/* 1 when the text is a single http(s) URL: no whitespace anywhere, scheme
 * "http://" or "https://" (case-insensitive) followed by a non-empty host
 * (the part before the first '/', '?', '#', ':' after any "user@"). */
int clip_kind_link_ok(const char *utf8, size_t len);

/* 1 when an item of kind `from` holding this payload may become `to`:
 * TEXT/LINK/PASSWORD convert among themselves when the target accepts the
 * payload (LINK and PASSWORD -> TEXT always do); IMAGE and FILE never
 * convert; converting to the same kind is refused. */
int clip_kind_can_convert(ClipKind from, ClipKind to, const char *utf8, size_t len, uint32_t char_count);

#ifdef __cplusplus
}
#endif

#endif
