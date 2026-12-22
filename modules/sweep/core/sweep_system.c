// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_system.h"

#include <string.h>

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

/* s starts with prefix, ignoring ASCII case. */
static int starts_ignore_case(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++) {
        if (!*s || ascii_lower((unsigned char)*s) != ascii_lower((unsigned char)*prefix))
            return 0;
    }
    return 1;
}

/* s is family or family + "." + anything, ignoring case. */
static int is_family(const char *s, const char *family)
{
    size_t n = strlen(family);
    return starts_ignore_case(s, family) && (s[n] == '\0' || s[n] == '.');
}

static int is_apple(const char *s)
{
    return is_family(s, "com.apple");
}

static int is_tmt(const char *s)
{
    return is_family(s, SWEEP_TMT_ID_FAMILY);
}

/* s equals the first n chars of id, or is that + "." + at least one more char. */
static int is_id_or_child_n(const char *s, const char *id, size_t n)
{
    if (n == 0 || strncmp(s, id, n) != 0)
        return 0;
    return s[n] == '\0' || (s[n] == '.' && s[n + 1] != '\0');
}

static int is_id_or_child(const char *s, const char *id)
{
    return is_id_or_child_n(s, id, strlen(id));
}

/* candidate is (a child of) self_id or of its ".beta" / prod sibling. */
static int is_self(const char *candidate, const char *self_id)
{
    size_t s;

    if (!self_id || !*self_id)
        return 0;
    if (is_id_or_child(candidate, self_id))
        return 1; /* also covers self + ".beta" */
    s = strlen(self_id);
    return s > 5 && strcmp(self_id + s - 5, ".beta") == 0 && is_id_or_child_n(candidate, self_id, s - 5);
}

SweepMatch sweep_id_match(const char *candidate, const char *bundle_id, const char *self_id,
                          const char *const *others, size_t n_others)
{
    SweepMatch match;
    size_t i, n;

    if (!candidate || !sweep_bundle_id_is_valid(bundle_id) || is_apple(candidate) || is_apple(bundle_id))
        return SWEEP_MATCH_NONE;
    n = strlen(bundle_id);
    if (strcmp(candidate, bundle_id) == 0)
        match = SWEEP_MATCH_EXACT;
    else if (is_id_or_child_n(candidate, bundle_id, n) && candidate[n] == '.')
        match = SWEEP_MATCH_PREFIX;
    else
        return SWEEP_MATCH_NONE;

    if (is_self(candidate, self_id))
        return SWEEP_MATCH_NONE;
    if (match == SWEEP_MATCH_PREFIX && is_tmt(candidate))
        return SWEEP_MATCH_NONE;
    for (i = 0; others && i < n_others; i++) {
        const char *o = others[i];
        /* Another installed app whose id extends the target's owns its own items. */
        if (o && is_id_or_child_n(o, bundle_id, n) && o[n] == '.' && is_id_or_child(candidate, o))
            return SWEEP_MATCH_NONE;
    }
    return match;
}

SweepMatch sweep_launch_plist_match(const char *name, const char *bundle_id, const char *self_id,
                                    const char *const *others, size_t n_others)
{
    char stem[256];
    size_t len;

    if (sweep_classify(SWEEP_ROOT_LAUNCH_AGENTS, name, bundle_id, NULL) == SWEEP_MATCH_NONE)
        return SWEEP_MATCH_NONE;
    len = strlen(name) - 6; /* classify guarantees the ".plist" suffix */
    if (len >= sizeof(stem))
        return SWEEP_MATCH_NONE;
    memcpy(stem, name, len);
    stem[len] = '\0';
    return sweep_id_match(stem, bundle_id, self_id, others, n_others);
}

SweepMatch sweep_keychain_match(const char *service, const char *access_group, const char *bundle_id,
                                const char *self_id, const char *const *others, size_t n_others)
{
    const char *id = access_group;

    /* An id-shaped service decides alone: when it names another app (or one
     * sweep_id_match rejects), the access group never overrides it. */
    if (service && is_apple(service))
        return SWEEP_MATCH_NONE;
    if (service && sweep_bundle_id_is_valid(service))
        return sweep_id_match(service, bundle_id, self_id, others, n_others);
    if (!access_group)
        return SWEEP_MATCH_NONE;
    /* group.<id>[.*] or <TEAMID>.<id>[.*]: compare the id part. */
    if (sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, access_group, bundle_id, NULL) == SWEEP_MATCH_GROUP)
        id = strncmp(access_group, "group.", 6) == 0 ? access_group + 6 : strchr(access_group, '.') + 1;
    return sweep_id_match(id, bundle_id, self_id, others, n_others);
}

int sweep_privacy_reset_allowed(const char *bundle_id, const char *self_id)
{
    char c;

    if (!bundle_id)
        return 0;
    c = bundle_id[0];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
        return 0;
    return sweep_id_match(bundle_id, bundle_id, self_id, NULL, 0) == SWEEP_MATCH_EXACT;
}

int sweep_sys_is_selectable(SweepSysKind kind)
{
    return kind == SWEEP_SYS_PRIVACY || kind == SWEEP_SYS_LAUNCH_USER || kind == SWEEP_SYS_KEYCHAIN;
}

int sweep_sys_default_checked(SweepSysKind kind, SweepMatch match)
{
    return kind == SWEEP_SYS_LAUNCH_USER && match == SWEEP_MATCH_EXACT;
}

int sweep_sys_in_select_all(SweepSysKind kind, SweepMatch match)
{
    return kind == SWEEP_SYS_PRIVACY || (kind == SWEEP_SYS_LAUNCH_USER && match == SWEEP_MATCH_EXACT);
}
