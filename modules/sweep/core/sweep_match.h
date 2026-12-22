// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef SWEEP_MATCH_H
#define SWEEP_MATCH_H

/* Sweep: which ~/Library entries belong to an app, and whether one may be
 * moved to the Trash. Pure string logic, no file system access; the app
 * layer lists directories, checks lstat and does the removal. */

typedef enum {
    SWEEP_ROOT_APP_SUPPORT,
    SWEEP_ROOT_CACHES,
    SWEEP_ROOT_LOGS,
    SWEEP_ROOT_HTTP_STORAGES,
    SWEEP_ROOT_WEBKIT,
    SWEEP_ROOT_CONTAINERS,
    SWEEP_ROOT_PREFERENCES,
    SWEEP_ROOT_SAVED_STATE,
    SWEEP_ROOT_COOKIES,
    SWEEP_ROOT_LAUNCH_AGENTS,
    SWEEP_ROOT_GROUP_CONTAINERS,
    SWEEP_ROOT_APP_SCRIPTS,
    SWEEP_ROOT_LIBRARY,          /* ~/Library itself (dir ""): NAME matches only */
    SWEEP_ROOT_COUNT
} SweepRoot;

typedef enum {
    SWEEP_MATCH_NONE,
    SWEEP_MATCH_EXACT,   /* <id>, <id>.plist, <id>.savedState, <id>.binarycookies */
    SWEEP_MATCH_PREFIX,  /* <id>.<more>: may belong to a sibling app */
    SWEEP_MATCH_GROUP,   /* <TEAMID>.<id>[.*] or group.<id>[.*] (Group Containers, Application Scripts) */
    SWEEP_MATCH_NAME     /* equals the app name, case-insensitive */
} SweepMatch;

/* Directory name under ~/Library ("" for ~/Library itself); NULL when root is out of range. */
const char *sweep_root_dir(SweepRoot root);

/* 1 for roots whose listing may make the OS ask to access other apps' data
 * (Containers, Group Containers); the UI asks the user before scanning them. */
int sweep_root_needs_consent(SweepRoot root);

/* 1 when bundle_id is reverse-DNS: at least 3 non-empty labels of [A-Za-z0-9-]. */
int sweep_bundle_id_is_valid(const char *bundle_id);

/* How entry (a single name inside root) relates to the app. app_name may be
 * NULL (no NAME matching). An invalid bundle_id never matches. */
SweepMatch sweep_classify(SweepRoot root, const char *entry, const char *bundle_id, const char *app_name);

/* 1 when entry, a PREFIX or GROUP match of bundle_id, is named after other_id: the id of another
 * installed app that extends bundle_id (<id>.<more>). Such an entry is that app's own data. */
int sweep_entry_is_claimed_by(SweepRoot root, const char *entry, const char *bundle_id, const char *other_id);

/* 1 for matches that are pre-selected in the UI (EXACT, GROUP). */
int sweep_match_is_default_checked(SweepMatch match);

/* 1 when the app must never be swept: invalid id, com.apple.*, path under
 * /System/, or self_id / its ".beta" sibling (either direction). */
int sweep_app_is_protected(const char *bundle_id, const char *app_path, const char *self_id);

/* 1 when root_path is absolute ("/..." or "X:\..."), has at least 3
 * components and no empty, "." or ".." component (no trailing separator). */
int sweep_root_path_is_safe(const char *root_path);

/* 1 when path is dir + one separator + one plain entry (non-empty, no '/' or
 * '\\', not "." or "..") and dir is absolute with no empty, "." or ".."
 * component and no trailing separator. String check only, no FS access. */
int sweep_path_is_entry_of(const char *path, const char *dir);

/* Final gate before the Trash: safe root, entry is one plain name (non-empty,
 * no '/' or '\\', not "." or ".."), not a symlink, match != NONE. */
int sweep_item_is_removable(const char *root_path, const char *entry, int is_symlink, SweepMatch match);

/* App groups and embedded code (from the app's code signature, read by the app layer). */

/* 1 when an app-group entitlement may be claimed by the app: after stripping every leading
 * "group.", "groups." and 10-char "<TEAMID>." prefix the rest is reverse-DNS, and neither the
 * whole value nor any stripped form is com.apple.* or a TMT id (com.tmt.utilities or below). */
int sweep_group_id_is_accepted(const char *group_id);

/* 1 when the bundle id of an embedded extension / login item may be treated as the app's own:
 * valid, not com.apple.*, not a TMT id, and neither equal to, a child of, nor a parent of any
 * of others (bundle ids of the other listed apps, or ids other apps embed). NULL / empty
 * entries are ignored. */
int sweep_embedded_id_is_accepted(const char *embedded_id, const char *const *others, unsigned count);

/* 1 when group_id is one of others (groups, or embedded extension ids, declared by other
 * installed apps): such a shared group is listed unchecked, such an embedded id is not
 * treated as the app's own. NULL entries are ignored. */
int sweep_group_is_shared(const char *group_id, const char *const *others, unsigned count);

/* GROUP when entry (in Group Containers or Application Scripts) is exactly an accepted
 * group_id; NONE for any other root or entry. */
SweepMatch sweep_classify_group(SweepRoot root, const char *entry, const char *group_id);

/* An entry against the bundle id of the app's own embedded extension or login item: only the
 * EXACT shape of sweep_classify (group folders come from declared app groups), never GROUP,
 * PREFIX or NAME. NONE when embedded_id is invalid, com.apple.* or a TMT id. */
SweepMatch sweep_classify_embedded(SweepRoot root, const char *entry, const char *embedded_id);

/* The stronger of two matches: EXACT and GROUP over PREFIX over NAME over NONE. */
SweepMatch sweep_match_stronger(SweepMatch a, SweepMatch b);

#endif
