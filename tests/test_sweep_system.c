// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_system.h"
#include "test_util.h"

#define B "com.example.probe"
#define SELF "com.tmt.utilities.sweep"
#define TMT "com.tmt.utilities"
#define CHROME "com.google.Chrome"

int main(void)
{
    const char *canary[] = {CHROME ".canary"};
    const char *same[] = {CHROME};
    const char *parent[] = {"com.google"};
    const char *pro[] = {B ".pro"};
    char long_name[301];

    /* Ids. */
    CHECK(sweep_id_match(B, B, SELF, NULL, 0) == SWEEP_MATCH_EXACT);
    CHECK(sweep_id_match(B ".agent", B, SELF, NULL, 0) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_id_match(B ".", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.example.probex", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.example", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(NULL, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("bad", "bad", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(B, NULL, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.apple.Finder", "com.apple.Finder", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("COM.APPLE.x", "COM.APPLE.x", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.apple", "com.apple.x", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.apple.x", "com.apple", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(SELF, SELF, SELF ".beta", NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(B, B, NULL, NULL, 0) == SWEEP_MATCH_EXACT);

    /* TMT apps: removing one never reaches another TMT app through a prefix. */
    CHECK(sweep_id_match(TMT, TMT, SELF, NULL, 0) == SWEEP_MATCH_EXACT);
    CHECK(sweep_id_match(TMT ".term", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(TMT ".pulse", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(TMT ".beta", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("COM.TMT.UTILITIES.clip", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(SELF ".beta", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(TMT ".term", TMT ".term", SELF, NULL, 0) == SWEEP_MATCH_EXACT);
    CHECK(sweep_id_match(TMT ".term.beta", TMT ".term", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(TMT ".term.x", TMT ".term", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    /* "com.tmt" is not a valid bundle id (two labels), so nothing matches it. */
    CHECK(sweep_id_match(TMT, "com.tmt", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match("com.tmt.other", "com.tmt", SELF, NULL, 0) == SWEEP_MATCH_NONE);
    /* The TMT family is matched by label, not by text prefix. */
    CHECK(sweep_id_match("com.tmt.utilitiesx.y", "com.tmt.utilitiesx", SELF, NULL, 0) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_keychain_match(TMT ".term", NULL, TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);

    /* Other installed apps whose id extends the target's. */
    CHECK(sweep_id_match(CHROME ".canary", CHROME, SELF, canary, 1) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(CHROME ".canary.helper", CHROME, SELF, canary, 1) == SWEEP_MATCH_NONE);
    CHECK(sweep_id_match(CHROME ".helper", CHROME, SELF, canary, 1) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_id_match(CHROME, CHROME, SELF, same, 1) == SWEEP_MATCH_EXACT);
    CHECK(sweep_id_match(CHROME ".helper", CHROME, SELF, parent, 1) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_id_match(CHROME ".helper", CHROME, SELF, NULL, 1) == SWEEP_MATCH_PREFIX);

    /* Launch plists. */
    CHECK(sweep_launch_plist_match(B ".plist", B, SELF, NULL, 0) == SWEEP_MATCH_EXACT);
    CHECK(sweep_launch_plist_match(B ".agent.plist", B, SELF, NULL, 0) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_launch_plist_match(B, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match(".plist", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match("com.example.probex.plist", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match("a/" B ".plist", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match("..", B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match(NULL, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    memset(long_name, 'a', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    memcpy(long_name, B ".", sizeof(B ".") - 1);
    memcpy(long_name + sizeof(long_name) - 7, ".plist", 6);
    CHECK(sweep_launch_plist_match(long_name, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match(B ".pro.plist", B, SELF, pro, 1) == SWEEP_MATCH_NONE);
    CHECK(sweep_launch_plist_match(TMT ".term.plist", TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);

    /* Keychain: service first, else access group. */
    CHECK(sweep_keychain_match(B, NULL, B, SELF, NULL, 0) == SWEEP_MATCH_EXACT);
    CHECK(sweep_keychain_match(B ".sync", NULL, B, SELF, NULL, 0) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_keychain_match(NULL, "ABCDE12345." B, B, SELF, NULL, 0) != SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(NULL, "group." B ".shared", B, SELF, NULL, 0) != SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(NULL, B, B, SELF, NULL, 0) != SWEEP_MATCH_NONE);
    /* Free-text service: the group decides. Id-shaped service: it decides alone. */
    CHECK(sweep_keychain_match("Probe Safe Storage", "ABCDE12345." B, B, SELF, NULL, 0) != SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match("other.service.name", "ABCDE12345." B, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(B ".pro", "ABCDE12345." B, B, SELF, pro, 1) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(TMT ".term", "ABCDE12345." TMT, TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(SELF, "group." TMT, TMT, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(NULL, "abcde12345." B, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match("com.apple.x", "ABCDE12345." B, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(NULL, "EQHXZ8M8AV." CHROME ".canary", CHROME, SELF, canary, 1) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(NULL, NULL, B, SELF, NULL, 0) == SWEEP_MATCH_NONE);
    CHECK(sweep_keychain_match(B ".pro", NULL, B, SELF, pro, 1) == SWEEP_MATCH_NONE);

    /* Privacy reset: only the exact, valid id of another app. */
    CHECK(sweep_privacy_reset_allowed(B, SELF) == 1);
    CHECK(sweep_privacy_reset_allowed(TMT, SELF) == 1);
    CHECK(sweep_privacy_reset_allowed(B, NULL) == 1);
    CHECK(sweep_privacy_reset_allowed("-rf.a.b", SELF) == 0);
    CHECK(sweep_privacy_reset_allowed("com.apple.Safari", SELF) == 0);
    CHECK(sweep_privacy_reset_allowed("Com.Apple.Safari", SELF) == 0);
    CHECK(sweep_privacy_reset_allowed(SELF, SELF) == 0);
    CHECK(sweep_privacy_reset_allowed(SELF ".beta", SELF) == 0);
    CHECK(sweep_privacy_reset_allowed("com.example", SELF) == 0);
    CHECK(sweep_privacy_reset_allowed(NULL, SELF) == 0);

    /* Row rules. */
    CHECK(sweep_sys_default_checked(SWEEP_SYS_LAUNCH_USER, SWEEP_MATCH_EXACT) == 1);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_LAUNCH_USER, SWEEP_MATCH_PREFIX) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_PRIVACY, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_PRIVACY, SWEEP_MATCH_PREFIX) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_LAUNCH_ADMIN, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_KEYCHAIN, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_GUIDE, SWEEP_MATCH_EXACT) == 0);
    CHECK(sweep_sys_default_checked(SWEEP_SYS_COUNT, SWEEP_MATCH_EXACT) == 0);
    for (int k = 0; k <= SWEEP_SYS_COUNT; k++) {
        int selectable = k == SWEEP_SYS_PRIVACY || k == SWEEP_SYS_LAUNCH_USER || k == SWEEP_SYS_KEYCHAIN;
        int select_all = k == SWEEP_SYS_PRIVACY || k == SWEEP_SYS_LAUNCH_USER;
        CHECK(sweep_sys_is_selectable((SweepSysKind)k) == selectable);
        CHECK(sweep_sys_in_select_all((SweepSysKind)k, SWEEP_MATCH_EXACT) == select_all);
    }
    /* A prefix-matched launch job may belong to another app: ticked by hand only. */
    CHECK(sweep_sys_in_select_all(SWEEP_SYS_LAUNCH_USER, SWEEP_MATCH_PREFIX) == 0);
    CHECK(sweep_sys_in_select_all(SWEEP_SYS_PRIVACY, SWEEP_MATCH_PREFIX) == 1);
    CHECK(sweep_sys_is_selectable((SweepSysKind)-1) == 0);

    return TEST_RESULT();
}
