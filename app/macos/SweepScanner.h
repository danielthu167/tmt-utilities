// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "SweepEntitlements.h"

#include "sweep_match.h"
#include "sweep_system.h"

NS_ASSUME_NONNULL_BEGIN

/// An installed app Sweep can offer. Built by SweepListApplications / SweepAppAtURL.
@interface SweepApp : NSObject
@property (nonatomic, readonly) NSURL *url;
@property (nonatomic, readonly) NSString *name;          // CFBundleName, else file name without .app
@property (nonatomic, readonly) NSString *bundleID;      // @"" when unreadable
@property (nonatomic, readonly, getter=isProtected) BOOL protected_;
@property (nonatomic) long long size;                    // -1 until computed
@end

typedef NS_ENUM(NSInteger, SweepItemKind) {
    SweepItemKindAppBundle,  // the .app itself
    SweepItemKindFile,       // a ~/Library leftover
    SweepItemKindHeader,     // the "System permissions & registrations" group row
    SweepItemKindSystem,     // a system registration (systemKind says which)
};

/// System Settings pane a guide row opens.
typedef NS_ENUM(NSInteger, SweepGuide) {
    SweepGuideNone,
    SweepGuideLoginItems,
    SweepGuideNotifications,
    SweepGuideMenuBar,
    SweepGuideVPN,           // VPN & network extensions (apps with a network extension)
};

/// One row of an app's footprint: the .app bundle, a ~/Library leftover, the
/// system group header or one system registration. Holds no display strings;
/// the controller builds them from the kind.
@interface SweepItem : NSObject
@property (nonatomic, readonly, nullable) NSURL *url;    // nil for header, privacy, keychain, guide rows
@property (nonatomic, readonly) SweepMatch match;        // NONE for the .app bundle row
@property (nonatomic, readonly) SweepItemKind kind;
@property (nonatomic, readonly) SweepSysKind systemKind; // SWEEP_SYS_COUNT unless kind is System
@property (nonatomic, readonly) BOOL isAppBundle;
/// The user can tick it: .app / leftovers unless needsPermission; system rows per sweep-core.
@property (nonatomic, readonly) BOOL isSelectable;
/// "Select all" ticks it: selectable .app / leftovers not shared with another app; system rows
/// per sweep-core (never keychain).
@property (nonatomic, readonly) BOOL inSelectAll;
@property (nonatomic) long long size;                    // -1 unknown
@property (nonatomic) BOOL needsPermission;
@property (nonatomic) BOOL checked;
@property (nonatomic, copy, nullable) NSString *jobLabel;   // user launch job to stop (Label matched)
@property (nonatomic, copy, nullable) NSData *keychainRef;  // persistent ref of a keychain item
@property (nonatomic, copy, nullable) NSString *service;
@property (nonatomic, copy, nullable) NSString *account;
@property (nonatomic) SweepGuide guide;
/// Name of another installed app that declares the same app group (row starts unticked).
@property (nonatomic, copy, nullable) NSString *sharedWith;

+ (instancetype)headerItem;
/// checked = sweep_sys_default_checked(kind, match).
+ (instancetype)systemItemWithKind:(SweepSysKind)kind url:(nullable NSURL *)url match:(SweepMatch)match;
@end

// All functions do blocking file I/O; call them off the main thread.

/// /Applications + ~/Applications, one level, sorted by name.
NSArray<SweepApp *> *SweepListApplications(void);
/// For drag & drop; nil when url is not a readable .app bundle.
SweepApp *_Nullable SweepAppAtURL(NSURL *url);
/// The .app row first, then every ~/Library entry sweep-core matches, except
/// ~/Library/LaunchAgents (listed as system rows by SweepFindSystemItems). Roots that need
/// the user's consent (Containers, Group Containers) are listed only when includeConsentRoots.
/// signature adds the app groups (GROUP); embeddedIDs (the app's own extension / login-item ids,
/// already filtered against other apps) match as EXACT; sharedGroups maps a group another
/// installed app declares to that app's name (listed unticked, sharedWith set). others = bundle
/// ids of the other listed apps: an entry named after one of them is left out.
NSArray<SweepItem *> *SweepFindItems(SweepApp *app, BOOL includeConsentRoots, SweepSignature *_Nullable signature,
                                     NSArray<NSString *> *_Nullable embeddedIDs,
                                     NSDictionary<NSString *, NSString *> *_Nullable sharedGroups,
                                     NSArray<NSString *> *_Nullable others);
/// Bytes on disk; -1 when url cannot be read. *denied is set when a permission error was hit.
long long SweepMeasure(NSURL *url, BOOL *_Nullable denied);
/// Fresh lstat + allowlisted parent + sweep_item_is_removable, right before the Trash.
/// NO for rows without a file (header, privacy, keychain, guide) and admin launch rows.
BOOL SweepItemStillRemovable(SweepItem *item);

NS_ASSUME_NONNULL_END
