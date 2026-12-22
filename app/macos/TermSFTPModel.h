// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "sftp_codec.h"

NS_ASSUME_NONNULL_BEGIN

extern NSErrorDomain const TermSFTPErrorDomain;
extern NSString *const TermSFTPStatusCodeKey;   // NSNumber: SFTP status (TermSFTPErrorStatus)
extern NSString *const TermSFTPExitStatusKey;   // NSNumber: ssh exit status (TermSFTPErrorDisconnected)
extern NSString *const TermSFTPSSHOutputKey;    // NSString: last 4 KiB of ssh's stderr, verbatim

typedef NS_ERROR_ENUM(TermSFTPErrorDomain, TermSFTPError) {
    TermSFTPErrorProtocol = 1,      // malformed reply, unknown type or request id
    TermSFTPErrorNotSFTP = 2,       // the first bytes are not an SFTP packet (login text)
    TermSFTPErrorVersion = 3,       // server version is not 3
    TermSFTPErrorDisconnected = 4,  // ssh exited or its pipes closed
    TermSFTPErrorStatus = 5,        // server STATUS other than OK
    TermSFTPErrorLocal = 6,         // local file system; NSUnderlyingErrorKey = NSPOSIXErrorDomain
    TermSFTPErrorCancelled = 7,
    TermSFTPErrorName = 8,          // name not usable (not UTF-8, unsafe, path too long)
    TermSFTPErrorExists = 9,        // an item of another kind already has this name
    TermSFTPErrorTooMany = 10,      // listing above 100 000 entries
};

typedef NS_ENUM(NSInteger, TermSFTPEntryKind) {
    TermSFTPEntryFile, TermSFTPEntryFolder, TermSFTPEntryLink, TermSFTPEntryOther, TermSFTPEntryUnknown,
};

/// One row of a pane: a local or remote folder entry.
@interface TermSFTPEntry : NSObject
- (instancetype)initWithName:(NSString *)name kind:(TermSFTPEntryKind)kind size:(nullable NSNumber *)size
                    modified:(nullable NSDate *)modified permissions:(uint32_t)permissions
                      hidden:(BOOL)hidden supported:(BOOL)supported NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@property (readonly, copy) NSString *name;
@property (readonly) TermSFTPEntryKind kind;
@property (readonly, nullable) NSNumber *size;      // files only; nil when unknown
@property (readonly, nullable) NSDate *modified;
@property (readonly) uint32_t permissions;         // mode incl. type bits; 0 = unknown
@property (readonly, getter=isHidden) BOOL hidden;
@property (readonly, getter=isSupported) BOOL supported;   // NO: name not UTF-8, listed dimmed
@end

/// Entries of a NAME reply: "." and ".." skipped; names failing sftp_name_safe dropped (counted in
/// *dropped); non-UTF-8 names kept unsupported with a Latin-1 display name; kind from attrs; hidden
/// = leading '.'.
NSArray<TermSFTPEntry *> *TermSFTPEntriesFromName(const SftpReply *reply, NSUInteger *_Nullable dropped);
TermSFTPEntry *TermSFTPEntryFromAttrs(NSString *name, const SftpAttrs *attrs);
/// Local folder contents (hidden ones flagged by NSURLIsHiddenKey); nil + TermSFTPErrorLocal
/// (errno from the underlying POSIX error, else EIO) when unreadable.
NSArray<TermSFTPEntry *> *_Nullable TermSFTPListLocal(NSURL *folder, NSError **error);
/// Folders first, then localizedStandardCompare:; hidden entries dropped unless showHidden.
NSArray<TermSFTPEntry *> *TermSFTPSortedEntries(NSArray<TermSFTPEntry *> *entries, BOOL showHidden);
/// Remote paths via sftp_path_join / sftp_path_parent. nil = unusable. JoinPath is for a name this
/// Mac introduces (an upload): sent NFC. JoinListedPath is for a name the server listed: sent as
/// it is, since a server that stores it decomposed knows no other spelling.
NSString *_Nullable TermSFTPJoinPath(NSString *folder, NSString *name);
NSString *_Nullable TermSFTPJoinListedPath(NSString *folder, NSString *name);
NSString *_Nullable TermSFTPParentPath(NSString *path);
NSString *TermSFTPExpandTilde(NSString *path, NSString *home);   // "~", "~/x"; others unchanged
/// Names (in order) that exist in existing, compared in NFC.
NSArray<NSString *> *TermSFTPConflictingNames(NSArray<NSString *> *names, NSArray<NSString *> *existing);
/// Downloaded file mode: remote & 0777 (0644 when unknown) | 0600, minus group/other write.
uint32_t TermSFTPDownloadMode(uint32_t remotePermissions, BOOL known);
NSError *TermSFTPStatusError(uint32_t code);
NSError *TermSFTPLocalError(int err);
NSError *TermSFTPMakeError(TermSFTPError code);
/// Localized reason (term.sftp.err.*): status 2/3/4/8/other, Disconnected, Protocol/NotSFTP/Version
/// (→ protocol), Name, Exists, TooMany, local ENOSPC / EACCES+EPERM / ENOENT / other errno.
/// Cancelled → @"" (callers never show it).
NSString *TermSFTPErrorText(NSError *error);

NS_ASSUME_NONNULL_END
