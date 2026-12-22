// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "hub_ipc.h"
#include "test_util.h"

int main(void)
{
    char buf[64];
    CHECK(hub_message_name(HUB_MSG_ANNOUNCE, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.announce");
    CHECK(hub_message_name(HUB_MSG_REQUEST, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.request");
    CHECK(hub_message_name(HUB_MSG_SET_ICON, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.set-icon");
    CHECK(hub_message_name(HUB_MSG_ANNOUNCE, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.announce.beta");
    CHECK(hub_message_name(HUB_MSG_SET_ICON, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.set-icon.beta");
    CHECK(hub_message_name(HUB_MSG_REC_TOGGLE, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.rec-toggle");
    CHECK(hub_message_name(HUB_MSG_REC_STOP, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.rec-stop");
    CHECK(hub_message_name(HUB_MSG_REC_STATE, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.rec-state.beta");
    CHECK(hub_message_name(HUB_MSG_ANNOUNCE, 0, buf, 8) == -1);
    CHECK(hub_message_name((HubMessage)99, 0, buf, sizeof buf) == -1);
    CHECK(hub_message_name(HUB_MSG_ANNOUNCE, 0, NULL, 0) == -1);

    static const HubAppState states[] = {
        HUB_STATE_NONE, HUB_STATE_MIC_MUTED, HUB_STATE_MIC_LIVE, HUB_STATE_CAM_IDLE, HUB_STATE_CAM_IN_USE,
    };
    for (size_t i = 0; i < sizeof states / sizeof states[0]; i++)
        CHECK(hub_state_parse(hub_state_name(states[i])) == states[i]);
    CHECK_STR(hub_state_name(HUB_STATE_MIC_MUTED), "mic-muted");
    CHECK_STR(hub_state_name((HubAppState)99), "none");
    CHECK(hub_state_parse("bogus") == HUB_STATE_NONE);
    CHECK(hub_state_parse(NULL) == HUB_STATE_NONE);

    CHECK(hub_message_name(HUB_MSG_SET_LANGUAGE, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.set-language");
    CHECK(hub_message_name(HUB_MSG_SET_LANGUAGE, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.set-language.beta");
    CHECK(hub_message_name(HUB_MSG_LANGUAGE_DEFERRED, 0, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.language-deferred");
    CHECK(hub_message_name(HUB_MSG_LANGUAGE_DEFERRED, 1, buf, sizeof buf) == 0);
    CHECK_STR(buf, "com.tmt.hub.language-deferred.beta");

    static const HubLanguage languages[] = { HUB_LANG_SYSTEM, HUB_LANG_EN, HUB_LANG_VI };
    for (size_t i = 0; i < sizeof languages / sizeof languages[0]; i++)
        CHECK(hub_language_parse(hub_language_code(languages[i])) == (int)languages[i]);
    CHECK_STR(hub_language_code(HUB_LANG_SYSTEM), "system");
    CHECK_STR(hub_language_code(HUB_LANG_EN), "en");
    CHECK_STR(hub_language_code(HUB_LANG_VI), "vi");
    CHECK_STR(hub_language_code((HubLanguage)99), "system");
    CHECK(hub_language_parse("fr") == -1);
    CHECK(hub_language_parse("") == -1);
    CHECK(hub_language_parse(NULL) == -1);

    const char *none[] = { "app" };
    const char *with[] = { "app", "-psn_0_1", HUB_RESET_ARG };
    const char *other[] = { "app", "--tmt-reset-x" };
    const char *holes[] = { "app", NULL };
    CHECK(hub_reset_requested(1, none) == 0);
    CHECK(hub_reset_requested(3, with) == 1);
    CHECK(hub_reset_requested(2, other) == 0);
    CHECK(hub_reset_requested(2, holes) == 0);
    CHECK(hub_reset_requested(0, NULL) == 0);
    CHECK_STR(HUB_RESET_ARG, "--tmt-reset");

    return TEST_RESULT();
}
