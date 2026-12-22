// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#include "usage_ledger.h"

NS_ASSUME_NONNULL_BEGIN

@class AppSettings;

/// Network panel section: range picker (Today · 24h · 7d · 30d), ↓/↑ totals
/// and per-hour or per-day bars read from a UsageLedger; hovering a bar shows
/// its own values.
@interface PulseUsageView : NSView

@property (nonatomic, nullable) const UsageLedger *ledger;   // not owned, main thread only
/// Restores the saved range when set; range changes are saved back.
@property (nonatomic, nullable) AppSettings *settings;

/// Recomputes totals and bars only when the ledger, range or hour changed.
- (void)reload;

@end

NS_ASSUME_NONNULL_END
