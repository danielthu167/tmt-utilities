// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Mic mute decision logic. Neutral C99: no OS headers, no I/O.
 * A device counts as muted when its mute flag is set, or, for devices without
 * a settable mute, when its input volume is 0 (volume fallback).
 */
#ifndef TMT_MIC_STATE_H
#define TMT_MIC_STATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MIC_MAX_DEVICES 32
/* Unmute level for a volume-only device whose earlier level is unknown
 * (stash lost to a crash or re-plug): audible, but never a jump to full gain. */
#define MIC_DEFAULT_RESTORE_VOLUME 0.75f

uint32_t mic_device_key(const char *utf8_id);

typedef struct {
    uint32_t id;
    int has_mute;     /* mute property exists and is settable */
    int mute;
    int has_volume;   /* volume scalar exists and is settable */
    float volume;     /* 0..1 */
} MicDeviceReading;

typedef struct {
    uint32_t id;
    float volume;
} MicStashEntry;

/* Volumes saved before the fallback set a device to 0, restored on unmute. */
typedef struct {
    MicStashEntry entries[MIC_MAX_DEVICES];
    size_t count;
} MicVolumeStash;

/* 1 when an input endpoint enumerated by `enumerator` (the bus driver name, e.g. "USB",
 * "HDAUDIO", "BTHENUM") is a software device rather than a microphone: only root-enumerated
 * drivers ("ROOT": virtual cables, mixers, streaming apps), ASCII case ignored. Unknown or
 * empty means a real device, so mute keeps covering it. */
int mic_enumerator_is_virtual(const char *enumerator);

int mic_reading_is_muted(const MicDeviceReading *r);
int mic_reading_can_control(const MicDeviceReading *r);
/* 1 when n > 0 and every reading is muted. Callers pass controllable devices only. */
int mic_readings_all_muted(const MicDeviceReading *r, size_t n);
/* 1 when at least one reading is muted. */
int mic_readings_any_muted(const MicDeviceReading *r, size_t n);

void mic_stash_clear(MicVolumeStash *s);
/* Replaces an existing entry for id. volume <= 0 is not stored (returns 0).
 * Returns -1 when the stash is full. */
int mic_stash_put(MicVolumeStash *s, uint32_t id, float volume);
/* Reads an entry without removing it. */
int mic_stash_get(const MicVolumeStash *s, uint32_t id, float *volume);
/* Removes an entry after a successful restore. */
int mic_stash_remove(MicVolumeStash *s, uint32_t id);
/* 1 and *volume set (entry removed) when found, else 0. */
int mic_stash_take(MicVolumeStash *s, uint32_t id, float *volume);
/* Volume to restore on unmute: the stashed one, or MIC_DEFAULT_RESTORE_VOLUME
 * when unknown (e.g. muted by a previous run that crashed). */
float mic_restore_volume(int found, float stashed);
/* Returns 1 and writes a volume target only when reconciliation must change
 * the endpoint. An already-live unmuted volume is deliberately preserved. */
int mic_volume_reconcile_target(int desired_muted, float current, int has_stash,
                                float stashed, float *target);
/* Platform result contract: -1 no controllable input, -2 partial failure, 0 all applied. */
int mic_control_result(size_t controllable, int scan_incomplete, int apply_failures);

#ifdef __cplusplus
}
#endif

#endif
