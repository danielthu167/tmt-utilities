// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef HUB_DEFAULTS_H
#define HUB_DEFAULTS_H

/* Default state of every TMT app, as a platform-neutral table. The bundled defaults file
 * (resources/macos/AppDefaults.plist) is loaded into it by the app layer; when that file is
 * missing or invalid the built-in table (the catalog's own values) is used. */

#include <stddef.h>

#include "hub_catalog.h"

typedef struct HubAppDefaults {
    const char *id; /* catalog id, e.g. "pulse" */
    int enabled;    /* 1: the app is on after a new install / Reset to Defaults */
    int show_icon;  /* 1: its menu bar icon shows until the user hides it */
    int launch_at_login; /* 1: the app adds itself to Open at Login on first run */
} HubAppDefaults;

typedef struct HubDefaults {
    int launch_at_login; /* "common": the starting value of every app's own launch_at_login
                          * (the Hub, not in the catalog, uses it as is) */
    HubAppDefaults apps[HUB_APP_COUNT];
} HubDefaults;

/* Fills out with the catalog's values: all apps enabled, icons per HubApp.icon_default,
 * Launch at Login on except Sweep, Term and Cal. Discards any earlier overrides. */
void hub_defaults_builtin(HubDefaults *out);

/* Overrides one app. Booleans are normalised to 0/1.
 * Returns 0, or -1 when defaults/id is NULL or id is not in the catalog (nothing changes). */
int hub_defaults_set_app(HubDefaults *d, const char *id, int enabled, int show_icon);

/* Overrides one app's Launch at Login. launch is normalised to 0/1.
 * Returns 0, or -1 when defaults/id is NULL or id is not in the catalog (nothing changes). */
int hub_defaults_set_app_launch(HubDefaults *d, const char *id, int launch);

/* NULL when d/id is NULL or id is unknown. */
const HubAppDefaults *hub_defaults_app(const HubDefaults *d, const char *id);

#endif
