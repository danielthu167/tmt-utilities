// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef SWEEP_SYSTEM_H
#define SWEEP_SYSTEM_H

/* Sweep: which system registrations (privacy grants, launch jobs, keychain
 * items) belong to the app being removed, and how their rows behave. Pure
 * string logic; the app layer reads and changes the system state. */

#include <stddef.h>

#include "sweep_match.h"

typedef enum {
    SWEEP_SYS_PRIVACY,      /* the app's privacy grants (reset as a whole) */
    SWEEP_SYS_LAUNCH_USER,  /* plist in the user's LaunchAgents: stopped, then trashed */
    SWEEP_SYS_LAUNCH_ADMIN, /* plist in a system launch folder: listed only */
    SWEEP_SYS_KEYCHAIN,     /* a generic password item */
    SWEEP_SYS_GUIDE,        /* only System Settings can remove it: a link there */
    SWEEP_SYS_COUNT
} SweepSysKind;

/* Every TMT app id is this or under it. */
#define SWEEP_TMT_ID_FAMILY "com.tmt.utilities"

/* How candidate (an id found in the system) relates to the app bundle_id:
 * EXACT when equal, PREFIX for bundle_id + "." + more. NONE for an invalid
 * bundle_id or NULL candidate; for com.apple or com.apple.* (any case); for
 * self_id, its ".beta" / prod sibling, or a child of either; for others[] ids
 * (installed apps) that extend bundle_id, or a child of one; and for a PREFIX
 * whose candidate is SWEEP_TMT_ID_FAMILY or under it (any case), so removing
 * one TMT app never reaches another. others may be NULL when n_others is 0;
 * NULL entries are skipped. */
SweepMatch sweep_id_match(const char *candidate, const char *bundle_id, const char *self_id,
                          const char *const *others, size_t n_others);

/* A plist file name in a launch folder: it must classify as a LaunchAgents
 * entry (<id>.plist EXACT, <id>.<more>.plist PREFIX) and its stem must pass
 * sweep_id_match. */
SweepMatch sweep_launch_plist_match(const char *name, const char *bundle_id, const char *self_id,
                                    const char *const *others, size_t n_others);

/* A keychain item by its service when the service is id-shaped (a valid
 * bundle id): then the service alone decides. Otherwise (NULL or free-text
 * service) by its access group: <id>[.*], <TEAMID>.<id>[.*] or
 * group.<id>[.*], the id part passing sweep_id_match. A com.apple service
 * never matches, whatever its group. */
SweepMatch sweep_keychain_match(const char *service, const char *access_group, const char *bundle_id,
                                const char *self_id, const char *const *others, size_t n_others);

/* 1 when bundle_id's privacy grants may be reset: it starts with a letter
 * or digit (never read as an option) and is an EXACT sweep_id_match of itself. */
int sweep_privacy_reset_allowed(const char *bundle_id, const char *self_id);

/* 1 for rows the user can tick: PRIVACY, LAUNCH_USER, KEYCHAIN. */
int sweep_sys_is_selectable(SweepSysKind kind);

/* 1 for rows ticked when listed: LAUNCH_USER with an EXACT match only. */
int sweep_sys_default_checked(SweepSysKind kind, SweepMatch match);

/* 1 for rows "Select all" ticks: PRIVACY, and LAUNCH_USER on an exact match only (a prefix
 * match may be another app's job). Never KEYCHAIN. */
int sweep_sys_in_select_all(SweepSysKind kind, SweepMatch match);

#endif
