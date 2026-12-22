// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_match.h"
#include "test_util.h"

#define ID "com.tinyspeck.slackmacgap"
#define SELF "com.tmt.utilities"

int main(void)
{
    /* Root directory names. */
    CHECK_STR(sweep_root_dir(SWEEP_ROOT_APP_SUPPORT), "Application Support");
    CHECK_STR(sweep_root_dir(SWEEP_ROOT_SAVED_STATE), "Saved Application State");
    CHECK_STR(sweep_root_dir(SWEEP_ROOT_GROUP_CONTAINERS), "Group Containers");
    CHECK(sweep_root_dir(SWEEP_ROOT_COUNT) == NULL);

    /* Roots whose listing may trigger the "access data from other apps" prompt. */
    for (int r = 0; r < SWEEP_ROOT_COUNT; r++) {
        int expected = r == SWEEP_ROOT_CONTAINERS || r == SWEEP_ROOT_GROUP_CONTAINERS;
        CHECK(sweep_root_needs_consent((SweepRoot)r) == expected);
    }
    CHECK(sweep_root_needs_consent((SweepRoot)-1) == 0);
    CHECK(sweep_root_needs_consent(SWEEP_ROOT_COUNT) == 0);

    /* Bundle ids. */
    CHECK(sweep_bundle_id_is_valid(ID) == 1);
    CHECK(sweep_bundle_id_is_valid("com.tmt-x.a1") == 1);
    CHECK(sweep_bundle_id_is_valid(NULL) == 0);
    CHECK(sweep_bundle_id_is_valid("") == 0);
    CHECK(sweep_bundle_id_is_valid("com.slack") == 0);
    CHECK(sweep_bundle_id_is_valid("com..a.b") == 0);
    CHECK(sweep_bundle_id_is_valid("com.a.b.") == 0);
    CHECK(sweep_bundle_id_is_valid("com/a/b") == 0);
    CHECK(sweep_bundle_id_is_valid("com.a.*") == 0);

    /* EXACT per root. */
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, ID, ID, "Slack") == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_LOGS, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_HTTP_STORAGES, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_WEBKIT, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_CONTAINERS, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_PREFERENCES, ID ".plist", ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_SAVED_STATE, ID ".savedState", ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_COOKIES, ID ".binarycookies", ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_LAUNCH_AGENTS, ID ".plist", ID, NULL) == SWEEP_MATCH_EXACT);

    /* Wrong shape for the root. */
    CHECK(sweep_classify(SWEEP_ROOT_PREFERENCES, ID, ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID ".plist", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_SAVED_STATE, ID, ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, ID, ID, NULL) == SWEEP_MATCH_NONE);

    /* PREFIX: only Application Support, Caches, LaunchAgents (<id>.*.plist). */
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID ".ShipIt", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, ID ".helper", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_LAUNCH_AGENTS, ID ".agent.plist", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_LAUNCH_AGENTS, ID ".agent", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LOGS, ID ".x", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_HTTP_STORAGES, ID ".Agent", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_WEBKIT, ID ".Agent", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_CONTAINERS, ID ".Agent.FinderSyncExt", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_COOKIES, ID ".x.binarycookies", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_PREFERENCES, ID ".x.plist", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID ".", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID "x", ID, NULL) == SWEEP_MATCH_NONE);

    /* HTTPStorages cookie jar. */
    CHECK(sweep_classify(SWEEP_ROOT_HTTP_STORAGES, ID ".binarycookies", ID, NULL) == SWEEP_MATCH_EXACT);

    /* Application Scripts: <id>, <id>.*, <TEAMID>.<id>[.*]. */
    CHECK_STR(sweep_root_dir(SWEEP_ROOT_APP_SCRIPTS), "Application Scripts");
    CHECK(sweep_classify(SWEEP_ROOT_APP_SCRIPTS, ID, ID, NULL) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SCRIPTS, ID ".FinderSyncExt", ID, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SCRIPTS, "BQR82RBBHL." ID, ID, NULL) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SCRIPTS, "Slack", ID, "Slack") == SWEEP_MATCH_NONE);

    /* ~/Library itself: NAME only, never a protected Library folder. */
    CHECK_STR(sweep_root_dir(SWEEP_ROOT_LIBRARY), "");
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Setapp", "com.setapp.DesktopClient", "Setapp") == SWEEP_MATCH_NAME);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, ID, ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Keychains", "com.foo.keychains", "Keychains") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "caches", "com.foo.caches", "Caches") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Mobile Documents", "com.foo.docs", "Mobile Documents") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Application Scripts", "com.foo.s", "Application Scripts") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Sounds", "com.foo.sounds", "Sounds") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "services", "com.foo.services", "Services") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Audio", "com.foo.audio", "Audio") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Autosave Information", "com.foo.a", "Autosave Information") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Photos", "com.foo.photos", "Photos") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Google", "com.google.drive", "Google") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LIBRARY, "Internet Plug-Ins", "com.foo.p", "Internet Plug-Ins") == SWEEP_MATCH_NONE);

    /* GROUP. */
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "BQR82RBBHL." ID, ID, NULL) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "BQR82RBBHL." ID ".shared", ID, NULL) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "group." ID, ID, NULL) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "group." ID ".x", ID, NULL) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "bqr82rbbhl." ID, ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "BQR82RBB." ID, ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "BQR82RBBHL." ID "x", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, "group." ID, ID, NULL) == SWEEP_MATCH_NONE);

    /* NAME: case-insensitive exact, length >= 3, only name-friendly roots. */
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "Slack", ID, "Slack") == SWEEP_MATCH_NAME);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "slack", ID, "Slack") == SWEEP_MATCH_NAME);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, "Slack", ID, "Slack") == SWEEP_MATCH_NAME);
    CHECK(sweep_classify(SWEEP_ROOT_LOGS, "Slack", ID, "Slack") == SWEEP_MATCH_NAME);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "Slack Helper", ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "Go", ID, "Go") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_PREFERENCES, "Slack", ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_COOKIES, "Slack", ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_LAUNCH_AGENTS, "Slack", ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_GROUP_CONTAINERS, "Slack", ID, "Slack") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "Slack", ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "..", ID, "..") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_APP_SUPPORT, "a/b", ID, "a/b") == SWEEP_MATCH_NONE);

    /* Channel isolation and invalid input. */
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, SELF ".beta", SELF, NULL) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, ID, "bad", NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, NULL, ID, NULL) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify(SWEEP_ROOT_COUNT, ID, ID, NULL) == SWEEP_MATCH_NONE);

    /* Default selection. */
    CHECK(sweep_match_is_default_checked(SWEEP_MATCH_EXACT) == 1);
    CHECK(sweep_match_is_default_checked(SWEEP_MATCH_GROUP) == 1);
    CHECK(sweep_match_is_default_checked(SWEEP_MATCH_PREFIX) == 0);
    CHECK(sweep_match_is_default_checked(SWEEP_MATCH_NAME) == 0);
    CHECK(sweep_match_is_default_checked(SWEEP_MATCH_NONE) == 0);

    /* Protected apps. */
    CHECK(sweep_app_is_protected(ID, "/Applications/Slack.app", SELF) == 0);
    CHECK(sweep_app_is_protected("com.apple.Safari", "/Applications/Safari.app", SELF) == 1);
    CHECK(sweep_app_is_protected("com.apple", "/Applications/X.app", SELF) == 1);
    CHECK(sweep_app_is_protected("com.foo.bar", "/System/Applications/Bar.app", SELF) == 1);
    CHECK(sweep_app_is_protected(SELF, "/Applications/TMT Utilities.app", SELF) == 1);
    CHECK(sweep_app_is_protected(SELF ".beta", "/Applications/TMT Utilities Beta.app", SELF) == 1);
    CHECK(sweep_app_is_protected(SELF, "/Applications/TMT Utilities.app", SELF ".beta") == 1);
    CHECK(sweep_app_is_protected("bad", "/Applications/X.app", SELF) == 1);
    CHECK(sweep_app_is_protected(ID, NULL, SELF) == 1);
    CHECK(sweep_app_is_protected(ID, "/Applications/Slack.app", NULL) == 0);

    /* Root paths. */
    CHECK(sweep_root_path_is_safe("/Users/u/Library/Caches") == 1);
    CHECK(sweep_root_path_is_safe("C:\\Users\\u\\AppData") == 1);
    CHECK(sweep_root_path_is_safe("/") == 0);
    CHECK(sweep_root_path_is_safe("/Users/u") == 0);
    CHECK(sweep_root_path_is_safe("Users/u/Library") == 0);
    CHECK(sweep_root_path_is_safe("/Users/u/../Library") == 0);
    CHECK(sweep_root_path_is_safe("/Users/u/./Library") == 0);
    CHECK(sweep_root_path_is_safe("/Users/u/Library/") == 0);
    CHECK(sweep_root_path_is_safe("/Users//u/Library") == 0);
    CHECK(sweep_root_path_is_safe(NULL) == 0);

    /* Path containment: path is one plain entry directly inside dir. */
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/x.plist", "/Library/LaunchDaemons") == 1);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/a/b", "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/../x", "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/", "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/.", "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemonsX/x", "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("Library/LaunchDaemons/x", "Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/../LaunchDaemons/x", "/Library/../LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/x", "/") == 0);
    CHECK(sweep_path_is_entry_of("/Library//x", "/Library/") == 0);
    CHECK(sweep_path_is_entry_of(NULL, "/Library/LaunchDaemons") == 0);
    CHECK(sweep_path_is_entry_of("/Library/LaunchDaemons/x", NULL) == 0);
    CHECK(sweep_path_is_entry_of("C:\\ProgramData\\x", "C:\\ProgramData") == 1);

    /* Removal gate. */
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", ID, 0, SWEEP_MATCH_EXACT) == 1);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", ID, 1, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", ID, 0, SWEEP_MATCH_NONE) == 0);
    CHECK(sweep_item_is_removable("/Users/u", ID, 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", "a/b", 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", "a\\b", 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", "..", 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", ".", 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", "", 0, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_item_is_removable("/Users/u/Library/Caches", NULL, 0, SWEEP_MATCH_EXACT) == 0);

    return TEST_RESULT();
}
