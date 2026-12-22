// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface PulsePublicIPResult : NSObject
@property (nonatomic, copy, nullable) NSString *ip, *country, *city, *isp;
@end

/// One GET to the TMT server's /api/v1/whoami; cached 5 minutes.
/// Main thread only. No body, no cookies, no identifiers.
@interface PulsePublicIP : NSObject
/// Calls completion on the main queue: cached result, fresh result, or nil on failure.
- (void)fetch:(void (^)(PulsePublicIPResult *_Nullable result))completion;
/// Drops the cache and any request in flight.
- (void)invalidate;
@end

NS_ASSUME_NONNULL_END
