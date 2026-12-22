// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_defaults.h"

#include <string.h>

void hub_defaults_builtin(HubDefaults *out)
{
    if (!out)
        return;
    out->launch_at_login = 1;
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        const HubApp *app = hub_app_at(i);
        out->apps[i].id = app->id;
        out->apps[i].enabled = 1;
        out->apps[i].show_icon = app->icon_default != 0;
        out->apps[i].launch_at_login = out->launch_at_login;
        /* On-demand tools and the calendar stay out of Open at Login. */
        if (strcmp(app->id, "sweep") == 0 || strcmp(app->id, "term") == 0 || strcmp(app->id, "cal") == 0)
            out->apps[i].launch_at_login = 0;
    }
}

static HubAppDefaults *find_app(HubDefaults *d, const char *id)
{
    if (!d || !id)
        return NULL;
    for (size_t i = 0; i < HUB_APP_COUNT; i++)
        if (d->apps[i].id && strcmp(d->apps[i].id, id) == 0)
            return &d->apps[i];
    return NULL;
}

int hub_defaults_set_app(HubDefaults *d, const char *id, int enabled, int show_icon)
{
    HubAppDefaults *a = find_app(d, id);
    if (!a)
        return -1;
    a->enabled = enabled != 0;
    a->show_icon = show_icon != 0;
    return 0;
}

int hub_defaults_set_app_launch(HubDefaults *d, const char *id, int launch)
{
    HubAppDefaults *a = find_app(d, id);
    if (!a)
        return -1;
    a->launch_at_login = launch != 0;
    return 0;
}

const HubAppDefaults *hub_defaults_app(const HubDefaults *d, const char *id)
{
    /* find_app only reads; the cast keeps one lookup for both const and non-const callers. */
    return find_app((HubDefaults *)d, id);
}
