// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include <stdint.h>

NS_ASSUME_NONNULL_BEGIN

/// Clocks for break_timer_tick: awake (CLOCK_UPTIME_RAW, stops in sleep) and continuous
/// (CLOCK_MONOTONIC_RAW, runs through sleep), in ms.
uint64_t BreakAwakeMs(void);
uint64_t BreakContinuousMs(void);
/// ms since the last real keyboard/mouse/trackpad event (HID system state). No permission.
uint64_t BreakIdleMs(void);
/// Local calendar day as YYYYMMDD (localtime_r).
uint32_t BreakToday(void);
/// Another app records the microphone on a physical device (macOS 14+ process objects:
/// IsRunningInput + an input-scope device whose transport is not virtual/aggregate — music on a
/// headset and TMT Wave's tap don't count; macOS 13: device-wide flag on physical input-only
/// devices) or any camera runs (CMIO IsRunningSomewhere). Logic mirrors mic_macos.c/cam_macos.c
/// (modules never depend on each other).
BOOL BreakMeetingActive(void);
/// Private CGSIsScreenWatcherPresent / SLSIsScreenWatcherPresent, resolved once with dlsym;
/// NO when missing (fail safe).
BOOL BreakScreenShared(void);
/// Frontmost app (not this one) is fullscreen, per break_fullscreen_window: a window on a display
/// that shows a fullscreen Space (private SLSCopyManagedDisplaySpaces, dlsym, fail safe), or a
/// window covering a display that sits above normal windows or whose app hides the menu bar
/// (currentSystemPresentationOptions). A zoomed ordinary window never counts. Titles are never
/// read, so no Screen Recording. Stack arrays: 64 windows, 16 displays.
BOOL BreakFrontmostFullscreen(void);
/// BREAK_HOLD_* bits (meeting, sharing, fullscreen).
unsigned BreakHoldNow(void);

NS_ASSUME_NONNULL_END
