// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Which network interfaces count toward Pulse's upload/download totals
 * (pure name rules, no OS headers, no allocation).
 *
 * When the primary (default-route) interface is known and present in the
 * sample, only that interface is counted: device-to-device links, VM
 * interfaces and link-local-only adapters can carry far more traffic than
 * the real uplink. Without a known primary (offline, lookup failed) the
 * backend's filtered set is counted instead.
 */
#ifndef TMT_PULSE_NET_SELECT_H
#define TMT_PULSE_NET_SELECT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Capacity of a cached interface name, NUL included (BSD IFNAMSIZ). */
#define PULSE_NET_IFNAME_CAP 16

/* 1 when `name` starts with a virtual / peer-to-peer / tunnel prefix
 * (awdl, llw, bridge, ap, anpi, anri, vmenet, feth, utun, ipsec, gif, stf, lo). */
int pulse_net_name_blocked(const char *name);

/* 1 when the interface `name` should be counted.
 *   eligible        - the interface passes the backend's fallback filter
 *   primary         - cached primary interface name; NULL or "" when unknown
 *   primary_present - 1 when the primary interface is up in this sample */
int pulse_net_counts_interface(const char *name, int eligible,
                               const char *primary, int primary_present);

#ifdef __cplusplus
}
#endif

#endif
