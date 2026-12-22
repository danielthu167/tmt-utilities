// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_catalog.h"

#include <stdio.h>
#include <string.h>

static const HubApp k_apps[HUB_APP_COUNT] = {
    /* id, name, background, icon_default (only Pulse's metrics show by default) */
    {"pulse", "TMT Pulse", 1, 1}, /* live metrics */
    {"clip", "TMT Clip", 1, 0},   /* clipboard watcher, hotkey */
    {"snap", "TMT Snap", 1, 0},   /* capture hotkeys */
    {"rec", "TMT Rec", 1, 0},     /* recording hotkey */
    {"mic", "TMT Mic", 1, 0},     /* mute hotkey, keeps mute on new devices */
    {"cam", "TMT Cam", 1, 0},     /* camera-in-use watcher */
    {"wave", "TMT Wave", 1, 0},   /* system audio meter, hotkeys */
    {"sweep", "TMT Sweep", 0, 0}, /* uninstaller */
    {"term", "TMT Term", 0, 0},   /* serial terminal */
    {"break", "TMT Break", 1, 0}, /* break reminders */
    {"cal", "TMT Cal", 1, 0},     /* lunar calendar */
};

const HubApp *hub_app_at(size_t index)
{
    return index < HUB_APP_COUNT ? &k_apps[index] : NULL;
}

const HubApp *hub_app_find(const char *id)
{
    if (!id)
        return NULL;
    for (size_t i = 0; i < HUB_APP_COUNT; i++)
        if (strcmp(k_apps[i].id, id) == 0)
            return &k_apps[i];
    return NULL;
}

int hub_app_icon_default(const char *id)
{
    const HubApp *app = hub_app_find(id);
    return app ? app->icon_default != 0 : 1;
}

int hub_bundle_id(const HubApp *app, int beta, char *buf, size_t len)
{
    if (!app || !buf || len == 0)
        return -1;
    int n = snprintf(buf, len, beta ? "com.tmt.utilities.%s.beta" : "com.tmt.utilities.%s", app->id);
    return (n < 0 || (size_t)n >= len) ? -1 : 0;
}
