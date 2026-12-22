// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Per-app network byte source for the current OS. The platform folds
 * per-flow counters into cumulative per-app counters (key = responsible
 * pid); net_apps (core, no OS headers) turns them into rates and a top-N.
 *
 * start/stop bracket the OS session (only while the Network panel is open)
 * and are called on the UI thread. `list` runs on the sampling worker and
 * returns -1 when the session is not running or the OS API is unavailable.
 */
#ifndef TMT_PULSE_NETAPPS_H
#define TMT_PULSE_NETAPPS_H

#include "net_apps.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Static, never NULL; valid for the lifetime of the process. */
const PulseNetAppSource *pulse_netapps_source(void);
/* 1 when running (started now or already), 0 when unavailable. */
int pulse_netapps_start(void);
/* Idempotent. After it returns no OS callback touches the tables. */
void pulse_netapps_stop(void);

#ifdef __cplusplus
}
#endif

#endif
