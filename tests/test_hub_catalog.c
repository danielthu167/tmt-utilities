// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_catalog.h"
#include "test_util.h"

int main(void)
{
    /* Canonical order = TMT_ALL_MODULES in cmake/products.cmake. */
    static const char *order[HUB_APP_COUNT] = {"pulse", "clip", "snap", "rec", "mic", "cam", "wave", "sweep", "term", "break", "cal"};
    for (size_t i = 0; i < HUB_APP_COUNT; i++)
        CHECK(hub_app_at(i) && strcmp(hub_app_at(i)->id, order[i]) == 0);
    CHECK(hub_app_at(HUB_APP_COUNT) == NULL);

    const HubApp *pulse = hub_app_find("pulse");
    CHECK(pulse != NULL);
    if (pulse)
        CHECK_STR(pulse->name, "TMT Pulse");
    /* Tools open on demand; everything else stays running. */
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        const HubApp *app = hub_app_at(i);
        int tool = strcmp(app->id, "sweep") == 0 || strcmp(app->id, "term") == 0;
        CHECK(app->background == !tool);
    }
    /* Only Pulse shows its menu bar icon until the user turns others on. */
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        const HubApp *app = hub_app_at(i);
        CHECK(app->icon_default == (strcmp(app->id, "pulse") == 0));
        CHECK(hub_app_icon_default(app->id) == app->icon_default);
    }
    CHECK(hub_app_icon_default("hub") == 1);
    CHECK(hub_app_icon_default(NULL) == 1);
    CHECK(hub_app_find("hub") == NULL);
    CHECK(hub_app_find("") == NULL);
    CHECK(hub_app_find(NULL) == NULL);

    char buf[64];
    CHECK(hub_bundle_id(pulse, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.utilities.pulse");
    CHECK(hub_bundle_id(pulse, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.utilities.pulse.beta");
    CHECK(hub_bundle_id(pulse, 1, buf, 10) == -1);
    CHECK(hub_bundle_id(NULL, 0, buf, sizeof buf) == -1);
    CHECK(hub_bundle_id(hub_app_find("break"), 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.utilities.break.beta");
    CHECK(hub_bundle_id(hub_app_find("cal"), 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.utilities.cal.beta");
    CHECK(hub_bundle_id(pulse, 0, buf, 0) == -1);

    return TEST_RESULT();
}
