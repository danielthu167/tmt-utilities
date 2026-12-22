// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_match.h"
#include "test_util.h"

#define GRP "group.io.tailscale.ipn"
#define TEAM_GRP "W5364U7YZB.io.tailscale.ipn"

int main(void)
{
    /* Group-id acceptance. */
    CHECK(sweep_group_id_is_accepted(GRP) == 1);
    CHECK(sweep_group_id_is_accepted(TEAM_GRP) == 1);
    CHECK(sweep_group_id_is_accepted("io.tailscale.ipn") == 1);
    CHECK(sweep_group_id_is_accepted(NULL) == 0);
    CHECK(sweep_group_id_is_accepted("") == 0);
    CHECK(sweep_group_id_is_accepted("group.") == 0);
    CHECK(sweep_group_id_is_accepted("group.io.x") == 0);          /* too few labels */
    CHECK(sweep_group_id_is_accepted("group.io..x.y") == 0);
    CHECK(sweep_group_id_is_accepted("group.io/x/y") == 0);
    CHECK(sweep_group_id_is_accepted("..") == 0);
    CHECK(sweep_group_id_is_accepted("group.com.apple.notes") == 0);
    CHECK(sweep_group_id_is_accepted("W5364U7YZB.com.apple.x") == 0);
    CHECK(sweep_group_id_is_accepted("com.apple.security.x") == 0);
    CHECK(sweep_group_id_is_accepted("group.com.tmt.utilities") == 0);
    CHECK(sweep_group_id_is_accepted("group.com.tmt.utilities.clip") == 0);
    CHECK(sweep_group_id_is_accepted("ABCDE12345.com.tmt.utilities.beta") == 0);
    CHECK(sweep_group_id_is_accepted("group.com.tmt.utilitiesx.a") == 1);
    /* Stacked prefixes are stripped one by one; every form is checked. */
    CHECK(sweep_group_id_is_accepted("group.W5364U7YZB.com.apple.x") == 0);
    CHECK(sweep_group_id_is_accepted("243LU875E5.groups.com.apple.podcasts") == 0);
    CHECK(sweep_group_id_is_accepted("ABCDE12345.group.com.tmt.utilities.clip") == 0);
    CHECK(sweep_group_id_is_accepted("groups.com.apple.x") == 0);
    CHECK(sweep_group_id_is_accepted("group.W5364U7YZB.io.tailscale.shared") == 1);
    CHECK(sweep_group_id_is_accepted("W5364U7YZB.io.tailscale.ipn.macos") == 1);
    CHECK(sweep_group_id_is_accepted("group.W5364U7YZB.") == 0);

    /* Group folders: exact group id only, only in Group Containers / Application Scripts. */
    CHECK(sweep_classify_group(SWEEP_ROOT_GROUP_CONTAINERS, GRP, GRP) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify_group(SWEEP_ROOT_APP_SCRIPTS, TEAM_GRP, TEAM_GRP) == SWEEP_MATCH_GROUP);
    CHECK(sweep_classify_group(SWEEP_ROOT_GROUP_CONTAINERS, GRP ".x", GRP) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify_group(SWEEP_ROOT_CONTAINERS, GRP, GRP) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify_group(SWEEP_ROOT_GROUP_CONTAINERS, "group.com.apple.notes", "group.com.apple.notes") ==
          SWEEP_MATCH_NONE);
    CHECK(sweep_classify_group(SWEEP_ROOT_GROUP_CONTAINERS, NULL, GRP) == SWEEP_MATCH_NONE);

    /* Shared groups. */
    {
        const char *others[] = { "group.a.b.c", NULL, GRP };
        CHECK(sweep_group_is_shared(GRP, others, 3) == 1);
        CHECK(sweep_group_is_shared(TEAM_GRP, others, 3) == 0);
        CHECK(sweep_group_is_shared(GRP, others, 1) == 0);
        CHECK(sweep_group_is_shared(GRP, NULL, 3) == 0);
        CHECK(sweep_group_is_shared(NULL, others, 3) == 0);
    }

    /* Embedded extension ids match exactly, never as PREFIX / NAME. */
#define EXT "io.tailscale.ipn.macsys.network-extension"
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CONTAINERS, EXT, EXT) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CACHES, EXT, EXT) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_PREFERENCES, EXT ".plist", EXT) == SWEEP_MATCH_EXACT);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_APP_SCRIPTS, EXT, EXT) == SWEEP_MATCH_EXACT);
    /* Group-shaped folders come only from declared app groups, never from an embedded id. */
    CHECK(sweep_classify_embedded(SWEEP_ROOT_APP_SCRIPTS, "W5364U7YZB." EXT, EXT) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_GROUP_CONTAINERS, "group.com.vendor.app.pro", "com.vendor.app") ==
          SWEEP_MATCH_NONE);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CACHES, EXT ".more", EXT) == SWEEP_MATCH_NONE);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CONTAINERS, "com.apple.x.y", "com.apple.x.y") == SWEEP_MATCH_NONE);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CONTAINERS, "com.tmt.utilities.clip", "com.tmt.utilities.clip") ==
          SWEEP_MATCH_NONE);
    CHECK(sweep_classify_embedded(SWEEP_ROOT_CONTAINERS, "x", "x") == SWEEP_MATCH_NONE);
    /* The app's own id would only give PREFIX for the extension under Caches. */
    CHECK(sweep_classify(SWEEP_ROOT_CACHES, EXT, "io.tailscale.ipn.macsys", NULL) == SWEEP_MATCH_PREFIX);

    /* Embedded-id acceptance: never Apple's, TMT's or another listed app's (or its child). */
    {
        const char *others[] = { "com.example.other", NULL, "", "io.tailscale.ipn" };
        CHECK(sweep_embedded_id_is_accepted(EXT, NULL, 0) == 1);
        CHECK(sweep_embedded_id_is_accepted("io.tailscale.ipn.macsys.network-extension", others, 3) == 1);
        CHECK(sweep_embedded_id_is_accepted(NULL, others, 4) == 0);
        CHECK(sweep_embedded_id_is_accepted("x", NULL, 0) == 0);
        CHECK(sweep_embedded_id_is_accepted("io..x.y", NULL, 0) == 0);
        CHECK(sweep_embedded_id_is_accepted("com.apple.share.extension", NULL, 0) == 0);
        CHECK(sweep_embedded_id_is_accepted("com.tmt.utilities.clip", NULL, 0) == 0);
        CHECK(sweep_embedded_id_is_accepted("com.example.other", others, 4) == 0);
        CHECK(sweep_embedded_id_is_accepted("com.example.other.helper", others, 4) == 0);
        CHECK(sweep_embedded_id_is_accepted("com.example.otherx.helper", others, 4) == 1);
        CHECK(sweep_embedded_id_is_accepted(EXT, others, 4) == 0);   /* child of io.tailscale.ipn */
        /* A parent of another app's id is not the target's own either. */
        {
            const char *pro[] = { "com.vendor.app.pro" };
            CHECK(sweep_embedded_id_is_accepted("com.vendor.app", pro, 1) == 0);
            CHECK(sweep_embedded_id_is_accepted("com.vendor.app.helper", pro, 1) == 1);
        }
    }
    CHECK(sweep_group_id_is_accepted("group.com.apple") == 0);

    /* An embedded id another installed app embeds too is shared (same list check as groups). */
    {
        const char *embeddedByOthers[] = { EXT };
        CHECK(sweep_group_is_shared(EXT, embeddedByOthers, 1) == 1);
        CHECK(sweep_group_is_shared("io.tailscale.ipn.login", embeddedByOthers, 1) == 0);
    }

    /* An entry named after another installed app whose id extends the target's is that app's. */
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.pro", "com.vendor.app", "com.vendor.app.pro") == 1);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_CACHES, "com.vendor.app.pro.helper", "com.vendor.app", "com.vendor.app.pro") == 1);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_GROUP_CONTAINERS, "group.com.vendor.app.pro", "com.vendor.app", "com.vendor.app.pro") == 1);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.helper", "com.vendor.app", "com.vendor.app.pro") == 0);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.pro", "com.vendor.app", "com.vendor.app") == 0);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.pro", "com.vendor.app", "com.vendor.application") == 0);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.pro", "com.vendor.app", "com.other.app") == 0);
    CHECK(sweep_entry_is_claimed_by(SWEEP_ROOT_APP_SUPPORT, "com.vendor.app.pro", "com.vendor.app", NULL) == 0);

    /* Strongest match wins. */
    CHECK(sweep_match_stronger(SWEEP_MATCH_PREFIX, SWEEP_MATCH_EXACT) == SWEEP_MATCH_EXACT);
    CHECK(sweep_match_stronger(SWEEP_MATCH_GROUP, SWEEP_MATCH_PREFIX) == SWEEP_MATCH_GROUP);
    CHECK(sweep_match_stronger(SWEEP_MATCH_NONE, SWEEP_MATCH_NAME) == SWEEP_MATCH_NAME);
    CHECK(sweep_match_stronger(SWEEP_MATCH_NAME, SWEEP_MATCH_PREFIX) == SWEEP_MATCH_PREFIX);
    CHECK(sweep_match_stronger(SWEEP_MATCH_EXACT, SWEEP_MATCH_NONE) == SWEEP_MATCH_EXACT);

    return TEST_RESULT();
}
