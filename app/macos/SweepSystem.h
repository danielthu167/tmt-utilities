// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#import "SweepScanner.h"

NS_ASSUME_NONNULL_BEGIN

/// Sweep's system registrations of another app: privacy grants, launch jobs,
/// keychain items and the System Settings panes only the user can change.
/// Matching and safety rules live in sweep-core (sweep_system.h); this layer
/// reads and changes the system with Foundation / Security / launchd APIs.

typedef NS_ENUM(NSInteger, SweepJobStop) {
    SweepJobStopDone,    // the job was removed from the user's launchd domain (or was not loaded)
    SweepJobStopNoJob,   // the plist has no Label: nothing to stop
    SweepJobStopFailed,  // not stopped: foreign Label, API missing or error; it may run until logout
};

/// argv for `tccutil reset All <bundleID>`; nil when sweep-core does not allow the reset.
NSArray<NSString *> *_Nullable SweepPrivacyResetArguments(NSString *bundleID, NSString *_Nullable selfID);
/// The Label of a launchd plist: regular file (never a symlink), at most 1 MiB, dictionary root.
NSString *_Nullable SweepLaunchLabel(NSString *plistPath);
/// Rows for the matching plists directly in dir. LAUNCH_USER rows get a jobLabel only
/// when the plist's Label matches the app too.
NSArray<SweepItem *> *SweepLaunchRows(NSString *dir, SweepSysKind kind, NSString *bundleID,
                                      NSString *_Nullable selfID, NSArray<NSString *> *others);
/// Rows for keychain attribute dictionaries (svce / agrp / acct + persistent ref) that match
/// the app; unticked. Items without a persistent ref are skipped.
NSArray<SweepItem *> *SweepKeychainRows(NSArray<NSDictionary *> *attributes, NSString *bundleID,
                                        NSString *_Nullable selfID, NSArray<NSString *> *others);
/// Login Items and Notifications rows, plus Menu Bar when menuBarPane.
NSArray<SweepItem *> *SweepGuideRows(BOOL menuBarPane);

// Blocking: call off the main thread. others = bundle ids of the other listed apps.

/// Header, privacy, user launch, admin launch, keychain and guide rows; empty for an invalid id.
NSArray<SweepItem *> *SweepFindSystemItems(SweepApp *app, NSString *_Nullable selfID, NSArray<NSString *> *others);
/// YES when this app has Full Disk Access: it can open the system (then the per-user) TCC
/// database, which only Full Disk Access allows. The first database that gives a definite answer
/// decides (EPERM/EACCES: NO); YES when neither is found (unknown). Never prompts.
BOOL SweepHasFullDiskAccess(void);
/// Runs /usr/bin/tccutil reset All <bundleID>; YES only on exit status 0.
BOOL SweepResetPrivacy(NSString *bundleID, NSString *_Nullable selfID);
/// Re-reads and re-matches the plist Label, then removes the job from the user's launchd domain.
SweepJobStop SweepStopUserJob(SweepItem *item, NSString *bundleID, NSString *_Nullable selfID, NSArray<NSString *> *others);
/// Re-reads the item by its persistent ref, re-matches it, then deletes it by ref.
BOOL SweepDeleteKeychainItem(SweepItem *item, NSString *bundleID, NSString *_Nullable selfID, NSArray<NSString *> *others);

#ifdef SWEEP_SYSTEM_TESTING
/// Runs executable with stdio on the null device; YES only when it exits normally with status 0
/// within timeout (it is terminated otherwise).
BOOL SweepRunQuietly(NSURL *executable, NSArray<NSString *> *arguments, NSTimeInterval timeout);
#endif

NS_ASSUME_NONNULL_END
