// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_catalog.h"
#include "hub_defaults.h"
#include "test_util.h"

int main(void)
{
    HubDefaults d;
    hub_defaults_builtin(&d);

    /* The built-in table mirrors the catalog: every app enabled, only Pulse shows its icon. */
    CHECK(d.launch_at_login == 1);
    {
        /* All 12 ids: 11 catalog apps plus the Hub, which is not in the catalog. */
        const char *on[] = {"pulse", "clip", "snap", "rec", "mic", "cam", "wave", "break"};
        const char *off[] = {"sweep", "term", "cal"};
        for (size_t i = 0; i < sizeof on / sizeof on[0]; i++)
            CHECK(hub_defaults_app(&d, on[i]) && hub_defaults_app(&d, on[i])->launch_at_login == 1);
        for (size_t i = 0; i < sizeof off / sizeof off[0]; i++)
            CHECK(hub_defaults_app(&d, off[i]) && hub_defaults_app(&d, off[i])->launch_at_login == 0);
        CHECK(hub_defaults_app(&d, "hub") == NULL);
        _Static_assert(HUB_APP_COUNT == 11, "eleven module apps");
    }
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        const HubApp *app = hub_app_at(i);
        const HubAppDefaults *a = hub_defaults_app(&d, app->id);
        CHECK(a != NULL);
        if (a) {
            CHECK_STR(a->id, app->id);
            CHECK(a->enabled == 1);
            CHECK(a->show_icon == app->icon_default);
        }
    }

    /* Overrides apply to the named app only. */
    CHECK(hub_defaults_set_app(&d, "clip", 0, 1) == 0);
    CHECK(hub_defaults_app(&d, "clip")->enabled == 0);
    CHECK(hub_defaults_app(&d, "clip")->show_icon == 1);
    CHECK(hub_defaults_app(&d, "snap")->enabled == 1);
    CHECK(hub_defaults_app(&d, "snap")->show_icon == 0);

    /* Unknown ids and bad arguments are refused and change nothing. */
    CHECK(hub_defaults_set_app(&d, "hub", 1, 1) == -1);
    CHECK(hub_defaults_set_app(&d, "", 1, 1) == -1);
    CHECK(hub_defaults_set_app(&d, NULL, 1, 1) == -1);
    CHECK(hub_defaults_set_app(NULL, "clip", 1, 1) == -1);
    CHECK(hub_defaults_app(&d, "hub") == NULL);
    CHECK(hub_defaults_app(&d, NULL) == NULL);
    CHECK(hub_defaults_app(NULL, "clip") == NULL);

    /* Per-app launch override touches one app, normalises, and keeps enabled/show_icon. */
    CHECK(hub_defaults_set_app_launch(&d, "sweep", 5) == 0);
    CHECK(hub_defaults_app(&d, "sweep")->launch_at_login == 1);
    CHECK(hub_defaults_app(&d, "term")->launch_at_login == 0);
    CHECK(hub_defaults_set_app_launch(&d, "pulse", 0) == 0);
    CHECK(hub_defaults_app(&d, "pulse")->launch_at_login == 0);
    CHECK(hub_defaults_app(&d, "pulse")->show_icon == 1);
    CHECK(hub_defaults_set_app_launch(&d, "hub", 1) == -1);
    CHECK(hub_defaults_set_app_launch(&d, "", 1) == -1);
    CHECK(hub_defaults_set_app_launch(&d, NULL, 1) == -1);
    CHECK(hub_defaults_set_app_launch(NULL, "clip", 1) == -1);

    /* Booleans are normalised to 0/1. */
    CHECK(hub_defaults_set_app(&d, "mic", 7, -3) == 0);
    CHECK(hub_defaults_app(&d, "mic")->enabled == 1);
    CHECK(hub_defaults_app(&d, "mic")->show_icon == 1);

    /* A fresh builtin call resets every override. */
    hub_defaults_builtin(&d);
    CHECK(hub_defaults_app(&d, "clip")->enabled == 1);
    CHECK(hub_defaults_app(&d, "clip")->show_icon == 0);
    CHECK(hub_defaults_app(&d, "sweep")->launch_at_login == 0);
    CHECK(hub_defaults_app(&d, "pulse")->launch_at_login == 1);

    return TEST_RESULT();
}
