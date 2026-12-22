// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef HUB_CATALOG_H
#define HUB_CATALOG_H

/* TMT module apps the Hub (TMT Utilities) knows about. Platform-neutral; the order matches
 * TMT_ALL_MODULES in cmake/products.cmake. */

#include <stddef.h>

#define HUB_APP_COUNT 11

typedef struct HubApp {
    const char *id;   /* "pulse" — also the cmake/products.cmake profile name */
    const char *name; /* "TMT Pulse" — brand name, not translated */
    int background;   /* 1: stays running to do its job (hotkeys, watchers, live menu bar);
                       * 0: a tool used on demand — opens its window at launch, skipped by
                       * the Hub's Start All */
    int icon_default; /* 1: its menu bar icon shows until the user hides it (new install,
                       * Reset to Defaults); 0: hidden until turned on from the Hub */
} HubApp;

/* NULL when index >= HUB_APP_COUNT. */
const HubApp *hub_app_at(size_t index);

/* NULL when id is NULL or unknown. */
const HubApp *hub_app_find(const char *id);

/* icon_default of the app with this id; 1 for NULL or an unknown id (never hide by mistake). */
int hub_app_icon_default(const char *id);

/* Writes "com.tmt.utilities.<id>" (beta: "…<id>.beta") into buf.
 * Returns 0, or -1 when app is NULL or the id does not fit. */
int hub_bundle_id(const HubApp *app, int beta, char *buf, size_t len);

#endif
