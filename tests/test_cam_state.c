// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cam_state.h"
#include "test_util.h"

int main(void)
{
    CHECK(!cam_usage_active(0, 0));
    CHECK(cam_usage_active(100, 0));
    CHECK(cam_usage_active(100, 99));
    CHECK(!cam_usage_active(100, 100));
    CHECK(!cam_usage_active(100, 101));

    int none[3] = { 0, 0, 0 };
    int one[3] = { 0, 1, 0 };
    CHECK(!cam_any_running(none, 3));
    CHECK(cam_any_running(one, 3));
    CHECK(!cam_any_running(one, 0));

    CHECK(cam_consent_parse("Allow") == CAM_CONSENT_ALLOW);
    CHECK(cam_consent_parse("DENY") == CAM_CONSENT_DENY);
    CHECK(cam_consent_parse("deny") == CAM_CONSENT_DENY);
    CHECK(cam_consent_parse("Denied") == CAM_CONSENT_UNKNOWN);
    CHECK(cam_consent_parse("") == CAM_CONSENT_UNKNOWN);
    CHECK(cam_consent_parse(NULL) == CAM_CONSENT_UNKNOWN);

    CHECK_STR(cam_consent_string(1), "Deny");
    CHECK_STR(cam_consent_string(0), "Allow");
    return TEST_RESULT();
}
