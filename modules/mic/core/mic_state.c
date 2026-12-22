// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "mic_state.h"

uint32_t mic_device_key(const char *utf8_id)
{
    if (!utf8_id || !*utf8_id)
        return 0;
    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)utf8_id; *p; p++) {
        hash ^= *p;
        hash *= 16777619u;
    }
    return hash;
}

int mic_enumerator_is_virtual(const char *enumerator)
{
    static const char kRoot[] = "ROOT";
    if (!enumerator)
        return 0;
    for (size_t i = 0; i < sizeof(kRoot); i++) {
        char c = enumerator[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (c != kRoot[i])
            return 0;
    }
    return 1;
}

int mic_reading_is_muted(const MicDeviceReading *r)
{
    if (r->has_mute)
        return r->mute != 0;
    return r->has_volume && r->volume <= 0.0f;
}

int mic_reading_can_control(const MicDeviceReading *r)
{
    return r->has_mute || r->has_volume;
}

int mic_readings_all_muted(const MicDeviceReading *r, size_t n)
{
    if (n == 0)
        return 0;
    for (size_t i = 0; i < n; i++) {
        if (!mic_reading_is_muted(&r[i]))
            return 0;
    }
    return 1;
}

int mic_readings_any_muted(const MicDeviceReading *r, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (mic_reading_is_muted(&r[i]))
            return 1;
    }
    return 0;
}

void mic_stash_clear(MicVolumeStash *s)
{
    s->count = 0;
}

int mic_stash_put(MicVolumeStash *s, uint32_t id, float volume)
{
    if (volume <= 0.0f)
        return 0;
    for (size_t i = 0; i < s->count; i++) {
        if (s->entries[i].id == id) {
            s->entries[i].volume = volume;
            return 0;
        }
    }
    if (s->count >= MIC_MAX_DEVICES)
        return -1;
    s->entries[s->count].id = id;
    s->entries[s->count].volume = volume;
    s->count++;
    return 0;
}

int mic_stash_take(MicVolumeStash *s, uint32_t id, float *volume)
{
    if (!mic_stash_get(s, id, volume))
        return 0;
    return mic_stash_remove(s, id);
}

int mic_stash_get(const MicVolumeStash *s, uint32_t id, float *volume)
{
    for (size_t i = 0; i < s->count; i++) {
        if (s->entries[i].id == id) {
            *volume = s->entries[i].volume;
            return 1;
        }
    }
    return 0;
}

int mic_stash_remove(MicVolumeStash *s, uint32_t id)
{
    for (size_t i = 0; i < s->count; i++) {
        if (s->entries[i].id == id) {
            s->entries[i] = s->entries[s->count - 1];
            s->count--;
            return 1;
        }
    }
    return 0;
}

float mic_restore_volume(int found, float stashed)
{
    return found ? stashed : MIC_DEFAULT_RESTORE_VOLUME;
}

int mic_volume_reconcile_target(int desired_muted, float current, int has_stash,
                                float stashed, float *target)
{
    if (!target)
        return 0;
    if (desired_muted) {
        if (current <= 0.0f)
            return 0;
        *target = 0.0f;
        return 1;
    }
    if (current > 0.0f)
        return 0;
    *target = mic_restore_volume(has_stash, stashed);
    return 1;
}

int mic_control_result(size_t controllable, int scan_incomplete, int apply_failures)
{
    if (controllable == 0)
        return -1;
    return scan_incomplete || apply_failures ? -2 : 0;
}
