// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Cam decision logic. Neutral C99: no OS headers, no I/O.
 */
#ifndef TMT_CAM_STATE_H
#define TMT_CAM_STATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAM_MAX_DEVICES 32

enum { CAM_CONSENT_UNKNOWN = 0, CAM_CONSENT_ALLOW = 1, CAM_CONSENT_DENY = 2 };

int cam_usage_active(uint64_t start, uint64_t stop);

/* 1 when at least one of the n flags is non-zero. */
int cam_any_running(const int *running, size_t n);
/* Parses a privacy consent value ("Allow"/"Deny", case-insensitive). */
int cam_consent_parse(const char *value);
/* Consent value to store for the requested state: "Deny" when blocked, else "Allow". */
const char *cam_consent_string(int blocked);

#ifdef __cplusplus
}
#endif

#endif
