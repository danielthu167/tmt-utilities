// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

#include "term_host.h"

@class TermVault;

NS_ASSUME_NONNULL_BEGIN

/// Add / edit sheet for one SSH host, plus the host-list edits the sidebar menu needs.
/// Every method needs an unlocked vault and the main queue.
@interface TermHostEditor : NSObject

/// term_host_valid, exposed for the editor's Save button and tests.
+ (BOOL)hostIsValid:(const TermHost *)h;
/// Copy with a new id and a localized " copy" suffix on the label. Secrets are not copied.
+ (TermHost)duplicateOfHost:(const TermHost *)h;
/// Replaces the host with the same id, or appends it; saves the list.
+ (BOOL)storeHost:(const TermHost *)h vault:(TermVault *)vault error:(NSError **)error;
/// Removes the host and its secrets, and clears jump_id on hosts that pointed at it.
+ (BOOL)deleteHostID:(NSString *)hostID vault:(TermVault *)vault error:(NSError **)error;

/// host nil = new host.
- (instancetype)initWithHost:(nullable NSValue *)host vault:(TermVault *)vault;
- (instancetype)init NS_UNAVAILABLE;
/// Id of the host being edited (new hosts get theirs at init).
@property (readonly) NSString *hostID;
/// done(YES) after the host (and secret) were saved.
- (void)beginSheetForWindow:(NSWindow *)window completion:(void (^)(BOOL saved, NSError *_Nullable error))done;

@end

NS_ASSUME_NONNULL_END
