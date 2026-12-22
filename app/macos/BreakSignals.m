// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakSignals.h"

#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMediaIO/CMIOHardware.h>

#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

#include "break_fullscreen.h"
#include "break_timer.h"

enum { kMaxDevices = 64, kMaxProcesses = 256, kMaxWindows = 64, kMaxDisplays = 16 };

#pragma mark - Clocks, idle, day

uint64_t BreakAwakeMs(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000u;
}

uint64_t BreakContinuousMs(void)
{
    return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1000000u;
}

uint64_t BreakIdleMs(void)
{
    // HID system state: real input devices only (a synthetic ⌘V does not reset it).
    double seconds = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState,
                                                            kCGAnyInputEventType);
    if (!(seconds > 0))
        return 0;
    return (uint64_t)(seconds * 1000.0);
}

uint32_t BreakToday(void)
{
    time_t now = time(NULL);
    struct tm local;
    if (!localtime_r(&now, &local))
        return 0;
    return (uint32_t)((local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday);
}

#pragma mark - Microphone

static AudioObjectPropertyAddress AudioAddr(AudioObjectPropertySelector sel, AudioObjectPropertyScope scope)
{
    AudioObjectPropertyAddress a = { sel, scope, kAudioObjectPropertyElementMain };
    return a;
}

/// Not a virtual or aggregate device (TMT Wave captures through a private aggregate device).
static BOOL AudioIsPhysical(AudioObjectID dev)
{
    AudioObjectPropertyAddress a = AudioAddr(kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal);
    UInt32 transport = 0, size = sizeof(transport);
    if (AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &transport) != noErr)
        return NO;
    return transport != kAudioDeviceTransportTypeVirtual && transport != kAudioDeviceTransportTypeAggregate;
}

static BOOL AudioHasStreams(AudioObjectID dev, AudioObjectPropertyScope scope)
{
    AudioObjectPropertyAddress a = AudioAddr(kAudioDevicePropertyStreams, scope);
    UInt32 size = 0;
    return AudioObjectGetPropertyDataSize(dev, &a, 0, NULL, &size) == noErr && size > 0;
}

static UInt32 AudioUInt32(AudioObjectID obj, AudioObjectPropertySelector sel)
{
    AudioObjectPropertyAddress a = AudioAddr(sel, kAudioObjectPropertyScopeGlobal);
    UInt32 value = 0, size = sizeof(value);
    if (AudioObjectGetPropertyData(obj, &a, 0, NULL, &size, &value) != noErr)
        return 0;
    return value;
}

/// macOS 14+: another process runs input on a physical device.
static BOOL ProcessRecordsMicrophone(void) API_AVAILABLE(macos(14.0))
{
    AudioObjectPropertyAddress list = AudioAddr(kAudioHardwarePropertyProcessObjectList,
                                                kAudioObjectPropertyScopeGlobal);
    AudioObjectID procs[kMaxProcesses];
    UInt32 size = sizeof(procs);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &list, 0, NULL, &size, procs) != noErr)
        return NO;
    pid_t own = getpid();
    for (UInt32 i = 0; i < size / sizeof(AudioObjectID); i++) {
        if (!AudioUInt32(procs[i], kAudioProcessPropertyIsRunningInput))
            continue;
        pid_t pid = -1;
        AudioObjectPropertyAddress pa = AudioAddr(kAudioProcessPropertyPID, kAudioObjectPropertyScopeGlobal);
        UInt32 psize = sizeof(pid);
        if (AudioObjectGetPropertyData(procs[i], &pa, 0, NULL, &psize, &pid) != noErr || pid == own)
            continue;
        AudioObjectPropertyAddress da = AudioAddr(kAudioProcessPropertyDevices, kAudioObjectPropertyScopeInput);
        AudioObjectID devs[kMaxDevices];
        UInt32 dsize = sizeof(devs);
        if (AudioObjectGetPropertyData(procs[i], &da, 0, NULL, &dsize, devs) != noErr)
            continue;
        for (UInt32 d = 0; d < dsize / sizeof(AudioObjectID); d++)
            if (AudioIsPhysical(devs[d]))
                return YES;
    }
    return NO;
}

/// macOS 13: the device-wide flag cannot tell playback from recording on an in+out device, so
/// only physical input-only devices count.
static BOOL InputOnlyDeviceRunning(void)
{
    AudioObjectPropertyAddress all = AudioAddr(kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal);
    AudioObjectID devs[kMaxDevices];
    UInt32 size = sizeof(devs);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &all, 0, NULL, &size, devs) != noErr)
        return NO;
    for (UInt32 i = 0; i < size / sizeof(AudioObjectID); i++) {
        if (!AudioHasStreams(devs[i], kAudioObjectPropertyScopeInput) ||
            AudioHasStreams(devs[i], kAudioObjectPropertyScopeOutput) || !AudioIsPhysical(devs[i]))
            continue;
        if (AudioUInt32(devs[i], kAudioDevicePropertyDeviceIsRunningSomewhere))
            return YES;
    }
    return NO;
}

#pragma mark - Camera

static BOOL CameraRunning(void)
{
    CMIOObjectPropertyAddress all = { kCMIOHardwarePropertyDevices, kCMIOObjectPropertyScopeGlobal,
                                      kCMIOObjectPropertyElementMain };
    CMIOObjectID devs[kMaxDevices];
    UInt32 size = 0, used = 0;
    if (CMIOObjectGetPropertyDataSize(kCMIOObjectSystemObject, &all, 0, NULL, &size) != kCMIOHardwareNoError)
        return NO;
    if (size > sizeof(devs))
        size = sizeof(devs);
    if (CMIOObjectGetPropertyData(kCMIOObjectSystemObject, &all, 0, NULL, size, &used, devs) != kCMIOHardwareNoError)
        return NO;
    CMIOObjectPropertyAddress streams = { kCMIODevicePropertyStreams, kCMIODevicePropertyScopeInput,
                                          kCMIOObjectPropertyElementMain };
    CMIOObjectPropertyAddress running = { kCMIODevicePropertyDeviceIsRunningSomewhere,
                                          kCMIOObjectPropertyScopeGlobal, kCMIOObjectPropertyElementMain };
    for (UInt32 i = 0; i < used / sizeof(CMIOObjectID); i++) {
        UInt32 ssize = 0;
        if (CMIOObjectGetPropertyDataSize(devs[i], &streams, 0, NULL, &ssize) != kCMIOHardwareNoError || ssize == 0)
            continue;
        UInt32 on = 0, onUsed = 0;
        if (CMIOObjectGetPropertyData(devs[i], &running, 0, NULL, sizeof(on), &onUsed, &on) == kCMIOHardwareNoError &&
            on != 0)
            return YES;
    }
    return NO;
}

BOOL BreakMeetingActive(void)
{
    BOOL mic;
    if (@available(macOS 14.0, *))
        mic = ProcessRecordsMicrophone();
    else
        mic = InputOnlyDeviceRunning();
    return mic || CameraRunning();
}

#pragma mark - Screen sharing

typedef bool (*BreakWatcherFn)(void);

BOOL BreakScreenShared(void)
{
    static BreakWatcherFn watcher;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        watcher = (BreakWatcherFn)dlsym(RTLD_DEFAULT, "CGSIsScreenWatcherPresent");
        if (!watcher)
            watcher = (BreakWatcherFn)dlsym(RTLD_DEFAULT, "SLSIsScreenWatcherPresent");
    });
    return watcher ? (watcher() ? YES : NO) : NO;
}

#pragma mark - Fullscreen

static BOOL NumberInt(NSDictionary *info, CFStringRef key, int *out)
{
    id value = info[(__bridge NSString *)key];
    if (![value isKindOfClass:NSNumber.class])
        return NO;
    *out = [value intValue];
    return YES;
}

typedef int (*BreakConnectionFn)(void);
typedef CFArrayRef (*BreakCopySpacesFn)(int);

enum { kSpaceTypeFullscreen = 4 };   // "type" of a Space in SLSCopyManagedDisplaySpaces

/// Marks each display whose current Space is a fullscreen one. Private SkyLight call resolved
/// once with dlsym; when missing nothing is marked (fail safe: only the public signals count).
/// "Main" is the single Space set shared by every display ("Displays have separate Spaces" off).
static void MarkFullscreenSpaces(const CGDirectDisplayID *ids, BreakDisplay *displays, uint32_t count)
{
    static BreakConnectionFn connection;
    static BreakCopySpacesFn copySpaces;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        connection = (BreakConnectionFn)dlsym(RTLD_DEFAULT, "SLSMainConnectionID");
        copySpaces = (BreakCopySpacesFn)dlsym(RTLD_DEFAULT, "SLSCopyManagedDisplaySpaces");
        if (!connection || !copySpaces) {
            connection = (BreakConnectionFn)dlsym(RTLD_DEFAULT, "CGSMainConnectionID");
            copySpaces = (BreakCopySpacesFn)dlsym(RTLD_DEFAULT, "CGSCopyManagedDisplaySpaces");
        }
    });
    if (!connection || !copySpaces)
        return;
    CFArrayRef list = copySpaces(connection());
    if (!list)
        return;
    NSMutableArray<NSString *> *uuids = [NSMutableArray arrayWithCapacity:count];
    for (uint32_t i = 0; i < count; i++) {
        CFUUIDRef uuid = CGDisplayCreateUUIDFromDisplayID(ids[i]);
        NSString *s = uuid ? CFBridgingRelease(CFUUIDCreateString(NULL, uuid)) : @"";
        if (uuid)
            CFRelease(uuid);
        [uuids addObject:s ?: @""];
    }
    for (NSDictionary *entry in (__bridge NSArray *)list) {
        if (![entry isKindOfClass:NSDictionary.class])
            continue;
        NSDictionary *current = entry[@"Current Space"];
        id type = [current isKindOfClass:NSDictionary.class] ? current[@"type"] : nil;
        if (![type isKindOfClass:NSNumber.class] || [type intValue] != kSpaceTypeFullscreen)
            continue;
        id display = entry[@"Display Identifier"];
        if (![display isKindOfClass:NSString.class])
            continue;
        BOOL all = [display isEqualToString:@"Main"];
        for (uint32_t i = 0; i < count; i++)
            if (all || [uuids[i] caseInsensitiveCompare:display] == NSOrderedSame)
                displays[i].fullscreen_space = 1;
    }
    CFRelease(list);
}

BOOL BreakFrontmostFullscreen(void)
{
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    pid_t pid = front.processIdentifier;
    if (!front || pid <= 0 || pid == getpid())
        return NO;
    // The frontmost app's options, as seen from here: HideMenuBar shows up for kiosk-style apps;
    // native fullscreen is found through its Space instead (FullScreen is not reported to others).
    NSApplicationPresentationOptions options = NSApp.currentSystemPresentationOptions;
    unsigned appFlags = 0;
    if (options & NSApplicationPresentationFullScreen)
        appFlags |= BREAK_APP_FULLSCREEN;
    if (options & NSApplicationPresentationHideMenuBar)
        appFlags |= BREAK_APP_HIDES_MENU_BAR;

    CGDirectDisplayID ids[kMaxDisplays];
    uint32_t displayCount = 0;
    if (CGGetActiveDisplayList(kMaxDisplays, ids, &displayCount) != kCGErrorSuccess || displayCount == 0)
        return NO;
    BreakDisplay displays[kMaxDisplays];
    for (uint32_t i = 0; i < displayCount; i++) {
        CGRect b = CGDisplayBounds(ids[i]);   // global, top-left origin like window bounds
        displays[i] = (BreakDisplay){ { b.origin.x, b.origin.y, b.size.width, b.size.height }, 0 };
    }
    MarkFullscreenSpaces(ids, displays, displayCount);

    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
                                                 kCGNullWindowID);
    if (!list)
        return NO;
    BreakWindow wins[kMaxWindows];
    size_t n = 0;
    for (NSDictionary *info in (__bridge NSArray *)list) {
        int owner = 0, layer = 0;
        if (!NumberInt(info, kCGWindowOwnerPID, &owner) || owner != pid || !NumberInt(info, kCGWindowLayer, &layer))
            continue;
        CGRect bounds;
        id dict = info[(__bridge NSString *)kCGWindowBounds];
        if (![dict isKindOfClass:NSDictionary.class] ||
            !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)dict, &bounds))
            continue;
        id alpha = info[(__bridge NSString *)kCGWindowAlpha];
        wins[n++] = (BreakWindow){ owner, layer, [alpha isKindOfClass:NSNumber.class] ? [alpha doubleValue] : 1.0,
                                   { bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height } };
        if (n == kMaxWindows)
            break;
    }
    CFRelease(list);
    return break_fullscreen_window(wins, n, pid, appFlags, displays, displayCount) ? YES : NO;
}

unsigned BreakHoldNow(void)
{
    unsigned hold = 0;
    if (BreakMeetingActive())
        hold |= BREAK_HOLD_MEETING;
    if (BreakScreenShared())
        hold |= BREAK_HOLD_SHARING;
    if (BreakFrontmostFullscreen())
        hold |= BREAK_HOLD_FULLSCREEN;
    return hold;
}
