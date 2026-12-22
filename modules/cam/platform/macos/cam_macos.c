// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cam_platform.h"
#include "cam_state.h"

#include <CoreMediaIO/CMIOHardware.h>
#include <dispatch/dispatch.h>
#include <stddef.h>

static CamChangeCallback g_cb;
static void *g_ctx;
static int g_started;
static CMIOObjectID g_listened[CAM_MAX_DEVICES];
static size_t g_listened_count;
static CMIOObjectPropertyListenerBlock g_device_block;
static CMIOObjectPropertyListenerBlock g_list_block;

static CMIOObjectPropertyAddress addr(CMIOObjectPropertySelector sel, CMIOObjectPropertyScope scope)
{
    CMIOObjectPropertyAddress a = { sel, scope, kCMIOObjectPropertyElementMain };
    return a;
}

/* Video devices = devices with at least one input stream. Fills up to max. */
static size_t camera_devices(CMIOObjectID *out, size_t max)
{
    CMIOObjectPropertyAddress all = addr(kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal);
    CMIOObjectID devs[128];
    UInt32 size = 0, used = 0;
    if (CMIOObjectGetPropertyDataSize(kCMIOObjectSystemObject, &all, 0, NULL, &size) != kCMIOHardwareNoError)
        return 0;
    if (size > sizeof(devs))
        size = sizeof(devs);   /* more devices than we track: the first 128 are enough */
    if (CMIOObjectGetPropertyData(kCMIOObjectSystemObject, &all, 0, NULL, size, &used, devs) != kCMIOHardwareNoError)
        return 0;
    size_t n = used / sizeof(CMIOObjectID), count = 0;
    CMIOObjectPropertyAddress streams = addr(kCMIODevicePropertyStreams, kCMIODevicePropertyScopeInput);
    for (size_t i = 0; i < n && count < max; i++) {
        UInt32 ssize = 0;
        if (CMIOObjectGetPropertyDataSize(devs[i], &streams, 0, NULL, &ssize) == kCMIOHardwareNoError && ssize > 0)
            out[count++] = devs[i];
    }
    return count;
}

static int device_running(CMIOObjectID dev)
{
    CMIOObjectPropertyAddress a = addr(kCMIODevicePropertyDeviceIsRunningSomewhere, kCMIOObjectPropertyScopeGlobal);
    UInt32 running = 0, used = 0;
    if (CMIOObjectGetPropertyData(dev, &a, 0, NULL, sizeof(running), &used, &running) != kCMIOHardwareNoError)
        return 0;
    return running != 0;
}

static void unlisten_devices(void)
{
    CMIOObjectPropertyAddress a = addr(kCMIODevicePropertyDeviceIsRunningSomewhere, kCMIOObjectPropertyScopeGlobal);
    for (size_t i = 0; i < g_listened_count; i++)
        CMIOObjectRemovePropertyListenerBlock(g_listened[i], &a, dispatch_get_main_queue(), g_device_block);
    g_listened_count = 0;
}

static void listen_devices(void)
{
    CMIOObjectPropertyAddress a = addr(kCMIODevicePropertyDeviceIsRunningSomewhere, kCMIOObjectPropertyScopeGlobal);
    CMIOObjectID devs[CAM_MAX_DEVICES];
    size_t n = camera_devices(devs, CAM_MAX_DEVICES);
    for (size_t i = 0; i < n; i++)
        if (CMIOObjectAddPropertyListenerBlock(devs[i], &a, dispatch_get_main_queue(), g_device_block) ==
            kCMIOHardwareNoError)
            g_listened[g_listened_count++] = devs[i];
}

int cam_platform_supported(void) { return 1; }

int cam_platform_start(CamChangeCallback cb, void *ctx)
{
    if (g_started)
        return 0;
    g_cb = cb;
    g_ctx = ctx;
    g_device_block = ^(UInt32 count, const CMIOObjectPropertyAddress *addresses) {
        (void)count;
        (void)addresses;
        if (g_cb)
            g_cb(g_ctx);
    };
    g_list_block = ^(UInt32 count, const CMIOObjectPropertyAddress *addresses) {
        (void)count;
        (void)addresses;
        unlisten_devices();
        listen_devices();
        if (g_cb)
            g_cb(g_ctx);
    };
    CMIOObjectPropertyAddress all = addr(kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal);
    if (CMIOObjectAddPropertyListenerBlock(kCMIOObjectSystemObject, &all, dispatch_get_main_queue(), g_list_block) !=
        kCMIOHardwareNoError)
        return -1;
    listen_devices();
    g_started = 1;
    return 0;
}

void cam_platform_stop(void)
{
    if (!g_started)
        return;
    CMIOObjectPropertyAddress all = addr(kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal);
    CMIOObjectRemovePropertyListenerBlock(kCMIOObjectSystemObject, &all, dispatch_get_main_queue(), g_list_block);
    unlisten_devices();
    g_started = 0;
    g_cb = NULL;
}

int cam_platform_has_camera(void)
{
    CMIOObjectID devs[CAM_MAX_DEVICES];
    return camera_devices(devs, CAM_MAX_DEVICES) > 0;
}

int cam_platform_in_use(void)
{
    CMIOObjectID devs[CAM_MAX_DEVICES];
    int running[CAM_MAX_DEVICES];
    size_t n = camera_devices(devs, CAM_MAX_DEVICES);
    for (size_t i = 0; i < n; i++)
        running[i] = device_running(devs[i]);
    return cam_any_running(running, n);
}

/* macOS offers no public way to switch a camera off. */
int cam_platform_can_block(void) { return 0; }
int cam_platform_is_blocked(void) { return 0; }

int cam_platform_set_blocked(int blocked)
{
    (void)blocked;
    return -1;
}
