// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_catalog.h"
#include "hub_migrate.h"
#include "test_util.h"

/* Every key the all-in-one persisted (inventory 2026-09-26) plus keys that must stay behind. */
static const char *k_keys[] = {
    "pulse.showMemory", "pulse.showCPU", "pulse.showTemperature", "pulse.showNetwork",
    "pulse.refreshInterval", "pulse.memoryShowsPressure",
    "NSStatusItem Preferred Position pulse.memory", "NSStatusItem Preferred Position pulse.cpu",
    "NSStatusItem Preferred Position pulse.temperature", "NSStatusItem Preferred Position pulse.network",
    "NSStatusItem Visible pulse.cpu",
    "clip.enabled", "clip.paused", "clip.shortcut",
    "snap.enabled", "snap.shortcuts", "snap.mode", "snap.outputSize",
    "rec.enabled", "rec.shortcut", "rec.mode", "rec.systemAudio", "rec.microphone", "rec.format", "rec.folder",
    "NSStatusItem Preferred Position rec", "NSStatusItem Visible rec",
    "mic.shortcut", "mic.unmuteOnQuit", "mic.mutedByApp",
    "cam.notify",
    "wave.enabled", "wave.shortcut", "wave.sparkles", "wave.meterHidden", "wave.hudHidden", "wave.overlay.origin",
    "hub.menuBarIcon", "hub.icon.clip", HUB_MIGRATE_MARKER,
};

int main(void)
{
    CHECK_STR(hub_legacy_domain(0), "com.tmt.utilities");
    CHECK_STR(hub_legacy_domain(1), "com.tmt.utilities.beta");

    CHECK(hub_migrate_owns_key("pulse", "pulse.refreshInterval") == 1);
    CHECK(hub_migrate_owns_key("pulse", "clip.enabled") == 0);
    CHECK(hub_migrate_owns_key("clip", "clip.shortcut") == 1);
    CHECK(hub_migrate_owns_key("clip", "pulse.showCPU") == 0);
    CHECK(hub_migrate_owns_key("rec", "rec.folder") == 1);
    CHECK(hub_migrate_owns_key("rec", "snap.mode") == 0);
    CHECK(hub_migrate_owns_key("snap", "snap.mode") == 1);
    CHECK(hub_migrate_owns_key("mic", "mic.shortcut") == 1);
    CHECK(hub_migrate_owns_key("mic", "mic.mutedByApp") == 0);
    CHECK(hub_migrate_owns_key("cam", "cam.notify") == 1);
    CHECK(hub_migrate_owns_key("wave", "wave.overlay.origin") == 1);
    CHECK(hub_migrate_owns_key("pulse", "NSStatusItem Preferred Position pulse.cpu") == 1);
    CHECK(hub_migrate_owns_key("pulse", "NSStatusItem Visible pulse.cpu") == 0);
    CHECK(hub_migrate_owns_key("rec", "NSStatusItem Preferred Position rec") == 1);
    CHECK(hub_migrate_owns_key("rec", "NSStatusItem Visible rec") == 0);
    CHECK(hub_migrate_owns_key("pulse", "pulsex") == 0);
    CHECK(hub_migrate_owns_key("pulse", "pulse") == 0);
    CHECK(hub_migrate_owns_key("pulse", "pulse.") == 0);
    CHECK(hub_migrate_owns_key("sweep", "sweep.app") == 0);
    CHECK(hub_migrate_owns_key("hub", "hub.icon.clip") == 0);
    /* Break never shipped in the all-in-one: nothing to take over. */
    CHECK(hub_migrate_owns_key("break", "break.workMinutes") == 0);
    CHECK(hub_migrate_owns_key("cal", "cal.statusFormat") == 0);
    CHECK(hub_migrate_owns_key("nope", "pulse.showCPU") == 0);
    CHECK(hub_migrate_owns_key(NULL, "pulse.showCPU") == 0);
    CHECK(hub_migrate_owns_key("pulse", NULL) == 0);
    CHECK(hub_migrate_owns_key("pulse", HUB_MIGRATE_MARKER) == 0);

    /* No key is owned by two apps. */
    for (size_t k = 0; k < sizeof k_keys / sizeof k_keys[0]; k++) {
        int owners = 0;
        for (size_t i = 0; i < HUB_APP_COUNT; i++)
            owners += hub_migrate_owns_key(hub_app_at(i)->id, k_keys[k]);
        CHECK(owners <= 1);
    }

    CHECK(hub_migrate_dir_at("pulse", 0) && strcmp(hub_migrate_dir_at("pulse", 0), "Pulse") == 0);
    CHECK(hub_migrate_dir_at("pulse", 1) == NULL);
    CHECK(hub_migrate_dir_at("clip", 0) && strcmp(hub_migrate_dir_at("clip", 0), "Clip") == 0);
    CHECK(hub_migrate_dir_at("clip", 1) == NULL);
    CHECK(hub_migrate_dir_at("snap", 0) == NULL);
    CHECK(hub_migrate_dir_at("break", 0) == NULL);
    CHECK(hub_migrate_dir_at("cal", 0) == NULL);
    CHECK(hub_migrate_dir_at("nope", 0) == NULL);
    CHECK(hub_migrate_dir_at(NULL, 0) == NULL);

    CHECK(hub_reset_keeps_key(HUB_MIGRATE_MARKER) == 1);
    CHECK(hub_reset_keeps_key("term.macros") == 1);
    CHECK(hub_reset_keeps_key("term.history") == 1);
    CHECK(hub_reset_keeps_key("AppleLanguages") == 0);
    CHECK(hub_reset_keeps_key("term.baud") == 0);
    CHECK(hub_reset_keeps_key(NULL) == 0);

    CHECK(hub_reset_keeps_windows_value("break", "Stats") == 1);
    CHECK(hub_reset_keeps_windows_value("break", "break.workMinutes") == 0);
    CHECK(hub_reset_keeps_windows_value("cal", "Stats") == 0);      /* only Break owns that name */
    CHECK(hub_reset_keeps_windows_value("term", "term.history") == 1);
    CHECK(hub_reset_keeps_windows_value("term", "Macro1") == 1);    /* Term's serial macros on Windows */
    CHECK(hub_reset_keeps_windows_value("term", "Macro4") == 1);
    CHECK(hub_reset_keeps_windows_value("term", "Macro12") == 1);
    CHECK(hub_reset_keeps_windows_value("term", "Macro") == 0);
    CHECK(hub_reset_keeps_windows_value("term", "Macro1x") == 0);
    CHECK(hub_reset_keeps_windows_value("term", "MacroBaud") == 0);
    CHECK(hub_reset_keeps_windows_value("term", "Baud") == 0);
    CHECK(hub_reset_keeps_windows_value("pulse", "Macro1") == 0);   /* only Term owns those names */
    CHECK(hub_reset_keeps_windows_value("pulse", "ShowPublicIP") == 0);
    CHECK(hub_reset_keeps_windows_value("pulse", "FirstRunDone") == 0);
    CHECK(hub_reset_keeps_windows_value("hub", "FirstRunDone") == 0);
    CHECK(hub_reset_keeps_windows_value(NULL, "Stats") == 0);
    CHECK(hub_reset_keeps_windows_value("break", NULL) == 0);

    return TEST_RESULT();
}
