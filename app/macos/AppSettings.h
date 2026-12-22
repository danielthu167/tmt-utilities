// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Pulse preferences persisted in NSUserDefaults. Launch at Login is not
/// stored here: SMAppService is the source of truth.
@interface AppSettings : NSObject

@property (nonatomic) BOOL showMemory;
@property (nonatomic) BOOL showCPU;
@property (nonatomic) BOOL showTemperature;
@property (nonatomic) BOOL showNetwork;
/// Status bar MEM column shows pressure instead of used memory.
@property (nonatomic) BOOL memoryShowsPressure;
/// Seconds; always 1, 2 or 5.
@property (nonatomic) NSInteger refreshInterval;
/// Data Usage range segment (0 Today, 1 24h, 2 7d, 3 30d); invalid -> 0.
@property (nonatomic) NSInteger usageRange;
/// Network panel queries the TMT server for public IP + location.
@property (nonatomic) BOOL showPublicIP;

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

@end

/// Channel-specific display name from Info.plist ("TMT Utilities" or
/// "TMT Utilities Beta"). UI strings take it as a %@ argument, never hardcoded.
NSString *TMTAppDisplayName(void);

NS_ASSUME_NONNULL_END
