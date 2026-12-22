// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "mic_state.h"
#include "test_util.h"

static MicDeviceReading dev(uint32_t id, int has_mute, int mute, int has_volume, float volume)
{
    MicDeviceReading r = { id, has_mute, mute, has_volume, volume };
    return r;
}

int main(void)
{
    CHECK(mic_device_key(NULL) == 0);
    CHECK(mic_device_key("") == 0);
    CHECK(mic_device_key("endpoint-a") == mic_device_key("endpoint-a"));
    CHECK(mic_device_key("endpoint-a") != mic_device_key("endpoint-b"));

    CHECK(mic_enumerator_is_virtual("ROOT"));
    CHECK(mic_enumerator_is_virtual("root"));
    CHECK(!mic_enumerator_is_virtual("ROOTS"));
    CHECK(!mic_enumerator_is_virtual("ROO"));
    CHECK(!mic_enumerator_is_virtual("USB"));
    CHECK(!mic_enumerator_is_virtual("HDAUDIO"));
    CHECK(!mic_enumerator_is_virtual(""));
    CHECK(!mic_enumerator_is_virtual(NULL));

    MicDeviceReading a = dev(1, 1, 1, 1, 0.8f);
    MicDeviceReading b = dev(2, 0, 0, 1, 0.0f);
    MicDeviceReading c = dev(3, 0, 0, 1, 0.5f);
    MicDeviceReading d = dev(4, 0, 0, 0, 0.0f);

    CHECK(mic_reading_is_muted(&a));
    CHECK(mic_reading_is_muted(&b));
    CHECK(!mic_reading_is_muted(&c));
    CHECK(!mic_reading_can_control(&d));
    CHECK(mic_reading_can_control(&b));

    MicDeviceReading both[] = { a, b };
    MicDeviceReading mixed[] = { a, c };
    CHECK(mic_readings_all_muted(both, 2));
    CHECK(!mic_readings_all_muted(mixed, 2));
    CHECK(!mic_readings_all_muted(both, 0));
    MicDeviceReading live[] = { c, c };
    CHECK(mic_readings_any_muted(mixed, 2));
    CHECK(!mic_readings_any_muted(live, 2));
    CHECK(!mic_readings_any_muted(both, 0));

    MicVolumeStash s;
    float v = 0.0f;
    mic_stash_clear(&s);
    CHECK(mic_stash_put(&s, 7, 0.6f) == 0);
    CHECK(mic_stash_put(&s, 7, 0.4f) == 0);   /* replace, not duplicate */
    CHECK(s.count == 1);
    CHECK(mic_stash_put(&s, 8, 0.0f) == 0);   /* zero is never stashed */
    CHECK(s.count == 1);
    CHECK(mic_stash_take(&s, 7, &v) == 1);
    CHECK_NEAR(v, 0.4f, 1e-6);
    CHECK(mic_stash_take(&s, 7, &v) == 0);
    CHECK(s.count == 0);

    for (uint32_t i = 0; i < MIC_MAX_DEVICES; i++)
        CHECK(mic_stash_put(&s, 100 + i, 0.5f) == 0);
    CHECK(mic_stash_put(&s, 999, 0.5f) == -1);

    CHECK_NEAR(mic_restore_volume(1, 0.3f), 0.3f, 1e-6);
    /* Nothing stashed (crash, re-plug): a moderate level, never full gain. */
    CHECK_NEAR(mic_restore_volume(0, 0.0f), MIC_DEFAULT_RESTORE_VOLUME, 1e-6);
    { const float restore = MIC_DEFAULT_RESTORE_VOLUME; CHECK(restore < 1.0f); }

    float target = -1.0f;
    CHECK(mic_volume_reconcile_target(1, 0.6f, 0, 0.0f, &target));
    CHECK_NEAR(target, 0.0f, 1e-6);
    CHECK(!mic_volume_reconcile_target(1, 0.0f, 0, 0.0f, &target));
    CHECK(mic_volume_reconcile_target(0, 0.0f, 1, 0.35f, &target));
    CHECK_NEAR(target, 0.35f, 1e-6);
    CHECK(mic_volume_reconcile_target(0, 0.0f, 0, 0.0f, &target));
    CHECK_NEAR(target, MIC_DEFAULT_RESTORE_VOLUME, 1e-6);
    /* Periodic reconciliation must preserve an already restored live volume. */
    CHECK(!mic_volume_reconcile_target(0, 0.35f, 0, 0.0f, &target));

    mic_stash_clear(&s);
    CHECK(mic_stash_put(&s, 42, 0.65f) == 0);
    CHECK(mic_stash_get(&s, 42, &v) == 1);
    CHECK_NEAR(v, 0.65f, 1e-6);
    CHECK(s.count == 1);
    CHECK(mic_stash_remove(&s, 42) == 1);
    CHECK(s.count == 0);

    CHECK(mic_control_result(0, 0, 0) == -1);
    CHECK(mic_control_result(1, 0, 0) == 0);
    CHECK(mic_control_result(1, 1, 0) == -2);
    CHECK(mic_control_result(1, 0, 1) == -2);
    /* A controllable endpoint that failed to apply is partial failure, not absent. */
    CHECK(mic_control_result(2, 0, 2) == -2);
    CHECK(mic_control_result(0, 1, 0) == -1);
    return TEST_RESULT();
}
