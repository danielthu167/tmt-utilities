// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Network info for the UI: the primary (default-route) interface plus its
 * local addresses. Not for the hot path -- call on panel open or on
 * network-change notification, not every sampler tick.
 */
#ifndef TMT_PULSE_NETINFO_H
#define TMT_PULSE_NETINFO_H

#include "monitor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PULSE_IF_NONE = 0, PULSE_IF_WIFI, PULSE_IF_ETHERNET, PULSE_IF_OTHER } PulseIfKind;

typedef struct {
    char name[16];   /* "en0" -- BSD name, not user-facing text */
    PulseIfKind kind;
    char ipv4[16];   /* "" when none */
    char ipv6[46];   /* first global (non link-local) address, "" when none */
} PulseNetInfo;

/* Not for the hot path: call on panel open / network change. */
MonitorResult pulse_netinfo_get(PulseNetInfo *info);

#ifdef __cplusplus
}
#endif

#endif
