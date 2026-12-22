// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "AppSettings.h"
#import "PulseMetric.h"
#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// Owns the Pulse status items (one per visible metric), their chart
/// histories, the shared dropdown panel and the sampling worker.
@interface PulseStatusController : NSObject <TMTSettingsSection>

- (instancetype)initWithSettings:(AppSettings *)settings NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// NO removes every Pulse item from the menu bar (sampling keeps running). Set before -start
/// to launch hidden without a flash; the Hub toggles it through the app's HubLink.
@property (nonatomic) BOOL menuBarVisible;

- (void)start;
/// Call after wake from sleep: drops stale rate baselines.
- (void)handleWake;
/// Call from applicationWillTerminate: saves the network usage ledger.
- (void)handleQuit;


- (NSView *)pulseSettingsView;   // Show toggles, memory mode, refresh rate
- (void)setShowMetric:(NSInteger)metric enabled:(BOOL)enabled;  // rebuilds items

@end

NS_ASSUME_NONNULL_END
