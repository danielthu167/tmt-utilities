// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

@class RecController;

NS_ASSUME_NONNULL_BEGIN

/// Rec's side of Wave's R key across apps: starts or stops a quick recording on REC_TOGGLE
/// (only while TMT Wave is the frontmost app, so no other local process can borrow Rec's
/// Screen Recording permission) and broadcasts REC_STATE when recording starts or stops.
/// Create it before the Hub link announces this app: Wave posts its request on that announce.
@interface TMTRecWaveLink : NSObject
- (instancetype)initWithRec:(RecController *)rec;
- (instancetype)init NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END
