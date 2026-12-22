// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Public IP lookup: one HTTPS GET to the TMT server's /api/v1/whoami (see
 * whoami.h). No body, no cookies, no credentials, no cache, no identifiers.
 * The UI calls it only while the user's "Show public IP" setting is on.
 */
#ifndef TMT_PULSE_PUBLICIP_H
#define TMT_PULSE_PUBLICIP_H

#include "monitor_types.h"
#include "whoami.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Blocking (up to a few PULSE_WHOAMI_TIMEOUT_MS): call it from a thread of its
 * own, never from the UI thread or the sampling worker. `beta` selects the
 * beta server. `user_agent` is the app name and version (UTF-8), nothing
 * about the user or the machine. MONITOR_OK fills `out`; any failure
 * (offline, TLS, status other than 200, oversized or invalid body) returns
 * MONITOR_UNAVAILABLE with `out` zeroed. */
MonitorResult pulse_publicip_fetch(int beta, const char *user_agent, PulseWhoami *out);

#ifdef __cplusplus
}
#endif

#endif
