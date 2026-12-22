// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_migrate.h"

#include <string.h>

typedef struct MigrateRule {
    const char *app_id;
    const char *prefix;         /* "<m>." — settings keys; NULL: none */
    const char *exact[5];       /* status item positions; NULL-terminated */
    const char *excluded[2];    /* runtime state of the old process; NULL-terminated */
    const char *dirs[2];        /* Application Support subfolders; NULL-terminated */
} MigrateRule;

/* NSStatusItem Visible <name> never moves: a module app's icon visibility is hub.menuBarIcon. */
static const MigrateRule k_rules[] = {
    {"pulse", "pulse.",
     {"NSStatusItem Preferred Position pulse.memory", "NSStatusItem Preferred Position pulse.cpu",
      "NSStatusItem Preferred Position pulse.temperature", "NSStatusItem Preferred Position pulse.network", NULL},
     {NULL}, {"Pulse", NULL}},
    {"clip", "clip.", {NULL}, {NULL}, {"Clip", NULL}},
    {"snap", "snap.", {NULL}, {NULL}, {NULL}},
    /* Rec builds carry Snap, but Snap's settings belong to TMT Snap. */
    {"rec", "rec.", {"NSStatusItem Preferred Position rec", NULL}, {NULL}, {NULL}},
    /* mic.mutedByApp: the old app's mute, restored by that app on quit — copying it could leave
     * the mic muted for good. */
    {"mic", "mic.", {NULL}, {"mic.mutedByApp", NULL}, {NULL}},
    {"cam", "cam.", {NULL}, {NULL}, {NULL}},
    {"wave", "wave.", {NULL}, {NULL}, {NULL}},
    {"sweep", NULL, {NULL}, {NULL}, {NULL}},
    {"term", NULL, {NULL}, {NULL}, {NULL}},
    {"break", NULL, {NULL}, {NULL}, {NULL}},   /* new after the split: nothing to take over */
    {"cal", NULL, {NULL}, {NULL}, {NULL}},     /* new after the split: nothing to take over */
};

static const MigrateRule *find_rule(const char *app_id)
{
    if (!app_id)
        return NULL;
    for (size_t i = 0; i < sizeof k_rules / sizeof k_rules[0]; i++)
        if (strcmp(k_rules[i].app_id, app_id) == 0)
            return &k_rules[i];
    return NULL;
}

static int in_list(const char *const *list, const char *key)
{
    for (; *list; list++)
        if (strcmp(*list, key) == 0)
            return 1;
    return 0;
}

const char *hub_legacy_domain(int beta)
{
    return beta ? "com.tmt.utilities.beta" : "com.tmt.utilities";
}

int hub_migrate_owns_key(const char *app_id, const char *key)
{
    const MigrateRule *rule = find_rule(app_id);
    if (!rule || !key)
        return 0;
    if (in_list(rule->exact, key))
        return 1;
    if (in_list(rule->excluded, key))
        return 0;
    if (!rule->prefix)
        return 0;
    size_t n = strlen(rule->prefix);
    return strncmp(key, rule->prefix, n) == 0 && key[n] != '\0';
}

const char *hub_migrate_dir_at(const char *app_id, size_t index)
{
    const MigrateRule *rule = find_rule(app_id);
    if (!rule)
        return NULL;
    for (size_t i = 0; rule->dirs[i]; i++)
        if (i == index)
            return rule->dirs[i];
    return NULL;
}

int hub_reset_keeps_key(const char *key)
{
    static const char *const kept[] = {HUB_MIGRATE_MARKER, "term.macros", "term.history", NULL};
    return key ? in_list(kept, key) : 0;
}

/* "Macro" followed by decimal digits only: the names Term's Windows window gives its serial
 * macros ("Macro1", "Macro2", ...). */
static int is_term_macro_value(const char *name)
{
    static const char prefix[] = "Macro";
    size_t n = sizeof prefix - 1;
    if (strncmp(name, prefix, n) != 0 || name[n] == '\0')
        return 0;
    for (const char *p = name + n; *p; p++)
        if (*p < '0' || *p > '9')
            return 0;
    return 1;
}

int hub_reset_keeps_windows_value(const char *app_id, const char *name)
{
    if (!app_id || !name)
        return 0;
    if (hub_reset_keeps_key(name))
        return 1;
    if (strcmp(app_id, "term") == 0)
        return is_term_macro_value(name);
    return strcmp(app_id, "break") == 0 && strcmp(name, "Stats") == 0;
}
