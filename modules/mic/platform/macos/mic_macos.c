// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "mic_platform.h"
#include "mic_state.h"

#include <CoreAudio/CoreAudio.h>
#include <dispatch/dispatch.h>
#include <stddef.h>

static MicChangeCallback g_cb;
static void *g_ctx;
static int g_started;
static int g_want_muted;         /* last state requested through set_muted */
static int g_enforcing;          /* 1 after set_muted: keep devices at g_want_muted */
static MicVolumeStash g_stash;
static AudioObjectID g_listened[MIC_MAX_DEVICES];
static AudioObjectPropertyAddress g_listened_mute[MIC_MAX_DEVICES], g_listened_vol[MIC_MAX_DEVICES];
static size_t g_listened_count;

static AudioObjectPropertyAddress addr(AudioObjectPropertySelector sel, AudioObjectPropertyScope scope)
{
    AudioObjectPropertyAddress a = { sel, scope, kAudioObjectPropertyElementMain };
    return a;
}

static int settable(AudioObjectID dev, const AudioObjectPropertyAddress *a)
{
    Boolean can = false;
    return AudioObjectHasProperty(dev, a) &&
           AudioObjectIsPropertySettable(dev, a, &can) == noErr && can;
}

/* Virtual (Teams/Zoom/BlackHole loopback) and aggregate devices are not
 * microphones: they relay audio from real devices, and some report a
 * settable mute that they then ignore, which would keep "all muted" false
 * forever. Muting the real inputs silences them anyway. */
static int is_physical(AudioObjectID dev)
{
    AudioObjectPropertyAddress a = addr(kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal);
    UInt32 transport = 0, size = sizeof(transport);
    if (AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &transport) != noErr)
        return 1;
    return transport != kAudioDeviceTransportTypeVirtual && transport != kAudioDeviceTransportTypeAggregate;
}

/* Input devices = physical devices with at least one input stream. Fills up to max. */
static size_t input_devices(AudioObjectID *out, size_t max)
{
    AudioObjectPropertyAddress all = addr(kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal);
    AudioObjectID devs[128];
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &all, 0, NULL, &size) != noErr)
        return 0;
    if (size > sizeof(devs))
        size = sizeof(devs);   /* more devices than we track: the first 128 are enough */
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &all, 0, NULL, &size, devs) != noErr)
        return 0;
    size_t n = size / sizeof(AudioObjectID), count = 0;
    AudioObjectPropertyAddress streams = addr(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput);
    for (size_t i = 0; i < n && count < max; i++) {
        UInt32 ssize = 0;
        if (AudioObjectGetPropertyDataSize(devs[i], &streams, 0, NULL, &ssize) == noErr && ssize > 0 &&
            is_physical(devs[i]))
            out[count++] = devs[i];
    }
    return count;
}

/* Many USB/Bluetooth/aggregate inputs expose mute/volume only per channel
 * (elements 1..N), not on the main element. Returns the element range to use:
 * *first == *last == Main when Main is settable, else 1..channels when
 * channel 1 is settable. 0 when the property is not controllable at all. */
static int element_range(AudioObjectID dev, AudioObjectPropertySelector sel, UInt32 *first, UInt32 *last)
{
    AudioObjectPropertyAddress a = addr(sel, kAudioObjectPropertyScopeInput);
    if (settable(dev, &a)) {
        *first = *last = kAudioObjectPropertyElementMain;
        return 1;
    }
    a.mElement = 1;
    if (!settable(dev, &a))
        return 0;
    UInt32 channels = 0;
    AudioObjectPropertyAddress cfg = addr(kAudioDevicePropertyStreamConfiguration, kAudioObjectPropertyScopeInput);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(dev, &cfg, 0, NULL, &size) == noErr && size >= sizeof(AudioBufferList)) {
        AudioBufferList list[8];   /* stack buffer: 8 lists hold far more buffers than any mic has */
        if (size > sizeof(list))
            size = sizeof(list);
        if (AudioObjectGetPropertyData(dev, &cfg, 0, NULL, &size, list) == noErr) {
            /* Bound by what was actually written, never by mNumberBuffers alone. */
            size_t fit = size > offsetof(AudioBufferList, mBuffers)
                ? (size - offsetof(AudioBufferList, mBuffers)) / sizeof(AudioBuffer) : 0;
            for (UInt32 i = 0; i < list[0].mNumberBuffers && i < fit; i++)
                channels += list[0].mBuffers[i].mNumberChannels;
        }
    }
    *first = 1;
    *last = channels > 0 ? channels : 1;
    return 1;
}

/* Reads element `first` (Main, or channel 1 as the representative). */
static MicDeviceReading read_device(AudioObjectID dev)
{
    MicDeviceReading r = { dev, 0, 0, 0, 0.0f };
    UInt32 first, last;
    if (element_range(dev, kAudioDevicePropertyMute, &first, &last)) {
        AudioObjectPropertyAddress a = addr(kAudioDevicePropertyMute, kAudioObjectPropertyScopeInput);
        a.mElement = first;
        UInt32 v = 0, size = sizeof(v);
        if (AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &v) == noErr) {
            r.has_mute = 1;
            r.mute = v != 0;
        }
    }
    if (element_range(dev, kAudioDevicePropertyVolumeScalar, &first, &last)) {
        AudioObjectPropertyAddress a = addr(kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeInput);
        a.mElement = first;
        Float32 v = 0;
        UInt32 size = sizeof(v);
        if (AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &v) == noErr) {
            r.has_volume = 1;
            r.volume = v;
        }
    }
    return r;
}

/* Writes one value to every element in the property's range. */
static int write_all_elements(AudioObjectID dev, AudioObjectPropertySelector sel, UInt32 size, const void *value)
{
    UInt32 first, last;
    if (!element_range(dev, sel, &first, &last))
        return -1;
    AudioObjectPropertyAddress a = addr(sel, kAudioObjectPropertyScopeInput);
    int failed = 0;
    for (UInt32 e = first; e <= last; e++) {
        a.mElement = e;
        if (AudioObjectSetPropertyData(dev, &a, 0, NULL, size, value) != noErr)
            failed = 1;
    }
    return failed ? -1 : 0;
}

static size_t read_all(MicDeviceReading *out)
{
    AudioObjectID devs[MIC_MAX_DEVICES];
    size_t n = input_devices(devs, MIC_MAX_DEVICES), count = 0;
    for (size_t i = 0; i < n; i++) {
        MicDeviceReading r = read_device(devs[i]);
        if (mic_reading_can_control(&r))
            out[count++] = r;
    }
    return count;
}

static int apply(const MicDeviceReading *r, int muted)
{
    if (r->has_mute) {
        UInt32 v = muted ? 1 : 0;
        return write_all_elements(r->id, kAudioDevicePropertyMute, sizeof(v), &v);
    }
    Float32 v;
    if (muted) {
        mic_stash_put(&g_stash, r->id, r->volume);
        v = 0.0f;
    } else {
        float stashed = 0.0f;
        int found = mic_stash_take(&g_stash, r->id, &stashed);
        if (r->volume > 0.0f && !found)
            return 0;   /* already audible, nothing of ours to restore */
        v = mic_restore_volume(found, stashed);
    }
    return write_all_elements(r->id, kAudioDevicePropertyVolumeScalar, sizeof(v), &v);
}

static OSStatus on_property(AudioObjectID obj, UInt32 n, const AudioObjectPropertyAddress *a, void *ctx);

/* Listens on the representative element read_device uses (Main or channel 1)
 * and remembers exactly which one, so removal matches even after the device
 * disappeared (its element range can no longer be read then). */
static void listen_device(size_t slot)
{
    AudioObjectID dev = g_listened[slot];
    UInt32 first = kAudioObjectPropertyElementMain, last;
    g_listened_mute[slot] = addr(kAudioDevicePropertyMute, kAudioObjectPropertyScopeInput);
    if (element_range(dev, kAudioDevicePropertyMute, &first, &last))
        g_listened_mute[slot].mElement = first;
    g_listened_vol[slot] = addr(kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeInput);
    first = kAudioObjectPropertyElementMain;
    if (element_range(dev, kAudioDevicePropertyVolumeScalar, &first, &last))
        g_listened_vol[slot].mElement = first;
    AudioObjectAddPropertyListener(dev, &g_listened_mute[slot], on_property, NULL);
    AudioObjectAddPropertyListener(dev, &g_listened_vol[slot], on_property, NULL);
}

static void unlisten_device(size_t slot)
{
    AudioObjectRemovePropertyListener(g_listened[slot], &g_listened_mute[slot], on_property, NULL);
    AudioObjectRemovePropertyListener(g_listened[slot], &g_listened_vol[slot], on_property, NULL);
}

static void relisten_devices(void)
{
    for (size_t i = 0; i < g_listened_count; i++)
        unlisten_device(i);
    g_listened_count = input_devices(g_listened, MIC_MAX_DEVICES);
    for (size_t i = 0; i < g_listened_count; i++)
        listen_device(i);
}

/* Main thread. Re-asserts the requested state on new devices and against
 * AGC raising the volume of a fallback device, then notifies the app. */
static void handle_change(int devices_changed)
{
    if (!g_started)
        return;
    if (devices_changed)
        relisten_devices();
    if (g_enforcing && g_want_muted) {
        MicDeviceReading r[MIC_MAX_DEVICES];
        size_t n = read_all(r);
        for (size_t i = 0; i < n; i++) {
            if (!mic_reading_is_muted(&r[i]))
                apply(&r[i], 1);
        }
    }
    if (g_cb)
        g_cb(g_ctx);
}

/* CoreAudio calls this on its own thread: hop to main. */
static OSStatus on_property(AudioObjectID obj, UInt32 n, const AudioObjectPropertyAddress *a, void *ctx)
{
    (void)obj;
    (void)ctx;
    int devices_changed = 0;
    for (UInt32 i = 0; i < n; i++) {
        if (a[i].mSelector == kAudioHardwarePropertyDevices ||
            a[i].mSelector == kAudioHardwarePropertyDefaultInputDevice)
            devices_changed = 1;
    }
    dispatch_async(dispatch_get_main_queue(), ^{ handle_change(devices_changed); });
    return noErr;
}

int mic_platform_supported(void)
{
    return 1;
}

int mic_platform_start(MicChangeCallback cb, void *ctx)
{
    if (g_started)
        return 0;
    g_cb = cb;
    g_ctx = ctx;
    mic_stash_clear(&g_stash);
    AudioObjectPropertyAddress devs = addr(kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal);
    AudioObjectPropertyAddress def = addr(kAudioHardwarePropertyDefaultInputDevice, kAudioObjectPropertyScopeGlobal);
    if (AudioObjectAddPropertyListener(kAudioObjectSystemObject, &devs, on_property, NULL) != noErr)
        return -1;
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &def, on_property, NULL);
    g_started = 1;
    relisten_devices();
    /* No enforcement until set_muted: a mute found at launch may be the user's
     * own (System Settings). The app re-asserts its own earlier mute (crash
     * leftover) by calling set_muted(1) from its persisted flag. */
    return 0;
}

void mic_platform_stop(void)
{
    if (!g_started)
        return;
    AudioObjectPropertyAddress devs = addr(kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal);
    AudioObjectPropertyAddress def = addr(kAudioHardwarePropertyDefaultInputDevice, kAudioObjectPropertyScopeGlobal);
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &devs, on_property, NULL);
    AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &def, on_property, NULL);
    for (size_t i = 0; i < g_listened_count; i++)
        unlisten_device(i);
    g_listened_count = 0;
    g_started = 0;
    g_cb = NULL;
    g_ctx = NULL;
}

int mic_platform_is_muted(void)
{
    MicDeviceReading r[MIC_MAX_DEVICES];
    size_t n = read_all(r);
    return mic_readings_all_muted(r, n);
}

int mic_platform_any_muted(void)
{
    MicDeviceReading r[MIC_MAX_DEVICES];
    size_t n = read_all(r);
    return mic_readings_any_muted(r, n);
}

int mic_platform_has_input(void)
{
    MicDeviceReading r[MIC_MAX_DEVICES];
    return read_all(r) > 0;
}

int mic_platform_set_muted(int muted)
{
    MicDeviceReading r[MIC_MAX_DEVICES];
    size_t n = read_all(r);
    g_want_muted = muted != 0;
    g_enforcing = 1;
    if (n == 0)
        return -1;
    int failed = 0;
    for (size_t i = 0; i < n; i++) {
        if (apply(&r[i], g_want_muted) != 0)
            failed = 1;
    }
    return failed ? -2 : 0;
}
