// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

@class WaveController;

NS_ASSUME_NONNULL_BEGIN

/// Wave's fullscreen R key records the screen through the separate TMT Rec app: posts
/// REC_TOGGLE / REC_STOP and mirrors Rec's REC_STATE onto Wave's recording badge. Launches Rec
/// in the background when it is installed but not running. Does nothing without TMT Rec.
@interface TMTWaveRecLink : NSObject
- (instancetype)initWithWave:(WaveController *)wave;
- (instancetype)init NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END
