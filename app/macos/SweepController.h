// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Sweep section: pick another app, review what it left under ~/Library and
/// what it registered with macOS (privacy grants, launch jobs, keychain items,
/// System Settings entries), then move the checked files to the Trash and
/// remove the checked registrations. Matching and safety rules live in
/// sweep-core (sweep_match.h, sweep_system.h); file and system work runs off
/// the main thread (SweepScanner, SweepSystem).
@interface SweepController : NSObject <TMTSettingsSection, NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@end

NS_ASSUME_NONNULL_END
