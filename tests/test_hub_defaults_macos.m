// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
// Bundled defaults file: the real AppDefaults.plist must be complete and equal today's catalog
// values (no behaviour change), and the loader must survive bad input.
#import <Foundation/Foundation.h>

#import "HubDefaults.h"

#include "test_util.h"

#ifndef TMT_DEFAULTS_PLIST
#error "TMT_DEFAULTS_PLIST must point at resources/macos/AppDefaults.plist"
#endif

static NSDictionary *real_plist(void)
{
    return [NSDictionary dictionaryWithContentsOfFile:@TMT_DEFAULTS_PLIST];
}

static void test_real_file_matches_catalog(void)
{
    NSDictionary *plist = real_plist();
    CHECK(plist != nil);

    NSDictionary *common = plist[@"common"];
    CHECK(common != nil);
    CHECK([common[@"enabled"] boolValue] == YES);
    CHECK([common[@"showIcon"] boolValue] == NO);
    CHECK([common[@"launchAtLogin"] boolValue] == YES);

    HubDefaults builtin, loaded;
    hub_defaults_builtin(&builtin);
    hub_defaults_builtin(&loaded);
    CHECK(HubDefaultsApply(plist, &loaded) == 0);

    CHECK(loaded.launch_at_login == 1);
    // Per-app launch at login: on except sweep, term, cal (same as the built-in table)
    for (size_t i = 0; i < HUB_APP_COUNT; i++)
        CHECK(loaded.apps[i].launch_at_login == builtin.apps[i].launch_at_login);
    CHECK(hub_defaults_app(&loaded, "pulse")->launch_at_login == 1);
    CHECK(hub_defaults_app(&loaded, "sweep")->launch_at_login == 0);
    CHECK(hub_defaults_app(&loaded, "term")->launch_at_login == 0);
    CHECK(hub_defaults_app(&loaded, "cal")->launch_at_login == 0);
    // Pulse has show_icon = 1
    CHECK(hub_defaults_app(&loaded, "pulse")->show_icon == 1);
    CHECK(hub_defaults_app(&loaded, "pulse")->enabled == 1);
    // Background apps: clip, snap, rec, mic, cam, wave, break, cal have show_icon = 0, enabled = 1
    const char *bg_apps[] = {"clip", "snap", "rec", "mic", "cam", "wave", "break", "cal"};
    for (size_t i = 0; i < sizeof bg_apps / sizeof bg_apps[0]; i++) {
        const HubAppDefaults *a = hub_defaults_app(&loaded, bg_apps[i]);
        CHECK(a != NULL);
        if (a) {
            CHECK(a->enabled == 1);
            CHECK(a->show_icon == 0);
        }
    }
    // On-demand tools (sweep, term) have enabled = 0, show_icon = 0
    CHECK(hub_defaults_app(&loaded, "sweep")->enabled == 0);
    CHECK(hub_defaults_app(&loaded, "sweep")->show_icon == 0);
    CHECK(hub_defaults_app(&loaded, "term")->enabled == 0);
    CHECK(hub_defaults_app(&loaded, "term")->show_icon == 0);
}

static void test_overrides_apply(void)
{
    HubDefaults d;
    hub_defaults_builtin(&d);
    NSDictionary *plist = @{
        @"common" : @{@"launchAtLogin" : @YES},
        @"apps" : @{
            @"clip" : @{@"enabled" : @NO, @"showIcon" : @YES},
            @"snap" : @{@"showIcon" : @YES, @"launchAtLogin" : @NO}, // enabled missing: keeps the built-in value
        },
    };
    CHECK(HubDefaultsApply(plist, &d) == 0);
    CHECK(d.launch_at_login == 1);
    CHECK(hub_defaults_app(&d, "clip")->launch_at_login == 1); // common applies to every app first
    CHECK(hub_defaults_app(&d, "cal")->launch_at_login == 1);
    CHECK(hub_defaults_app(&d, "clip")->enabled == 0);
    CHECK(hub_defaults_app(&d, "clip")->show_icon == 1);
    CHECK(hub_defaults_app(&d, "snap")->enabled == 1);
    CHECK(hub_defaults_app(&d, "snap")->show_icon == 1);
    CHECK(hub_defaults_app(&d, "snap")->launch_at_login == 0); // per-app override wins
    CHECK(hub_defaults_app(&d, "pulse")->show_icon == 1); // untouched
}

static void test_bad_input_is_skipped(void)
{
    HubDefaults d;
    hub_defaults_builtin(&d);
    NSDictionary *plist = @{
        @"common" : @{@"launchAtLogin" : @"yes"},
        @"apps" : @{
            @"nope" : @{@"enabled" : @NO},                 // unknown app
            @"mic" : @{@"enabled" : @"no"},                // wrong type
            @"cam" : @"off",
            @"term" : @{@"launchAtLogin" : @"no"},         // wrong type                              // not a dictionary
            @"wave" : @{@"enabled" : @NO, @"showIcon" : @YES}, // fine
        },
    };
    CHECK(HubDefaultsApply(plist, &d) == 5);
    CHECK(d.launch_at_login == 1); // bad common value keeps the built-in one
    CHECK(hub_defaults_app(&d, "term")->launch_at_login == 0);
    CHECK(hub_defaults_app(&d, "mic")->enabled == 1);
    CHECK(hub_defaults_app(&d, "cam")->enabled == 1);
    CHECK(hub_defaults_app(&d, "wave")->enabled == 0);

    // Not a dictionary at all: nothing changes, nothing crashes.
    HubDefaults e;
    hub_defaults_builtin(&e);
    CHECK(HubDefaultsApply((NSDictionary *)@[ @1 ], &e) == 0);
    CHECK(HubDefaultsApply(nil, &e) == 0);
    CHECK(HubDefaultsApply(@{}, NULL) == 0);
    CHECK(hub_defaults_app(&e, "clip")->enabled == 1);
}

static void test_load_without_bundle_file(void)
{
    // A bundle without AppDefaults.plist (here: /tmp) yields exactly the built-in table.
    HubDefaults builtin, loaded;
    hub_defaults_builtin(&builtin);
    HubDefaultsLoad([NSBundle bundleWithPath:@"/tmp"], &loaded);
    CHECK(loaded.launch_at_login == builtin.launch_at_login);
    for (size_t i = 0; i < HUB_APP_COUNT; i++) {
        CHECK(loaded.apps[i].enabled == builtin.apps[i].enabled);
        CHECK(loaded.apps[i].show_icon == builtin.apps[i].show_icon);
        CHECK(loaded.apps[i].launch_at_login == builtin.apps[i].launch_at_login);
    }
}

int main(void)
{
    @autoreleasepool {
        test_real_file_matches_catalog();
        test_overrides_apply();
        test_bad_input_is_skipped();
        test_load_without_bundle_file();
    }
    return TEST_RESULT();
}
