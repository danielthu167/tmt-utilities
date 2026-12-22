// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSFTPModel.h"

#include <errno.h>
#include <sys/stat.h>

#include "sftp_path.h"

NSErrorDomain const TermSFTPErrorDomain = @"TermSFTPErrorDomain";
NSString *const TermSFTPStatusCodeKey = @"TermSFTPStatusCode";
NSString *const TermSFTPExitStatusKey = @"TermSFTPExitStatus";
NSString *const TermSFTPSSHOutputKey = @"TermSFTPSSHOutput";

@implementation TermSFTPEntry

- (instancetype)initWithName:(NSString *)name kind:(TermSFTPEntryKind)kind size:(NSNumber *)size
                    modified:(NSDate *)modified permissions:(uint32_t)permissions
                      hidden:(BOOL)hidden supported:(BOOL)supported
{
    if ((self = [super init])) {
        _name = [name copy];
        _kind = kind;
        _size = size;
        _modified = modified;
        _permissions = permissions;
        _hidden = hidden;
        _supported = supported;
    }
    return self;
}

@end

static TermSFTPEntryKind kind_of(const SftpAttrs *a)
{
    switch (sftp_attrs_kind(a)) {
    case SFTP_KIND_FILE:  return TermSFTPEntryFile;
    case SFTP_KIND_DIR:   return TermSFTPEntryFolder;
    case SFTP_KIND_LINK:  return TermSFTPEntryLink;
    case SFTP_KIND_OTHER: return TermSFTPEntryOther;
    default:              return TermSFTPEntryUnknown;
    }
}

static TermSFTPEntry *entry_from(NSString *name, const SftpAttrs *attrs, BOOL supported)
{
    TermSFTPEntryKind kind = kind_of(attrs);
    NSNumber *size = (kind == TermSFTPEntryFile && (attrs->flags & SFTP_ATTR_SIZE)) ? @(attrs->size) : nil;
    NSDate *mod = (attrs->flags & SFTP_ATTR_ACMODTIME) ? [NSDate dateWithTimeIntervalSince1970:attrs->mtime] : nil;
    uint32_t perm = (attrs->flags & SFTP_ATTR_PERMISSIONS) ? attrs->permissions : 0;
    return [[TermSFTPEntry alloc] initWithName:name kind:kind size:size modified:mod permissions:perm
                                        hidden:[name hasPrefix:@"."] supported:supported];
}

TermSFTPEntry *TermSFTPEntryFromAttrs(NSString *name, const SftpAttrs *attrs)
{
    return entry_from(name, attrs, YES);
}

NSArray<TermSFTPEntry *> *TermSFTPEntriesFromName(const SftpReply *reply, NSUInteger *dropped)
{
    NSMutableArray *out = [NSMutableArray arrayWithCapacity:reply->count];
    NSUInteger bad = 0;
    SftpNameIter it;
    SftpName e;
    sftp_name_begin(&it, reply);
    while (sftp_name_next(&it, &e)) {
        if ((e.name_len == 1 && e.name[0] == '.') || (e.name_len == 2 && e.name[0] == '.' && e.name[1] == '.'))
            continue;
        if (!sftp_name_safe(e.name, e.name_len)) {
            bad++;
            continue;
        }
        NSString *name = [[NSString alloc] initWithBytes:e.name length:e.name_len encoding:NSUTF8StringEncoding];
        BOOL supported = name != nil;
        if (!name)
            name = [[NSString alloc] initWithBytes:e.name length:e.name_len encoding:NSISOLatin1StringEncoding];
        if (!name) {
            bad++;
            continue;
        }
        [out addObject:entry_from(name, &e.attrs, supported)];
    }
    if (dropped)
        *dropped = bad;
    return out;
}

NSError *TermSFTPMakeError(TermSFTPError code)
{
    return [NSError errorWithDomain:TermSFTPErrorDomain code:code userInfo:nil];
}

NSError *TermSFTPStatusError(uint32_t code)
{
    return [NSError errorWithDomain:TermSFTPErrorDomain code:TermSFTPErrorStatus
                           userInfo:@{TermSFTPStatusCodeKey: @(code)}];
}

NSError *TermSFTPLocalError(int err)
{
    NSError *posix = [NSError errorWithDomain:NSPOSIXErrorDomain code:err userInfo:nil];
    return [NSError errorWithDomain:TermSFTPErrorDomain code:TermSFTPErrorLocal
                           userInfo:@{NSUnderlyingErrorKey: posix}];
}

/// The POSIX errno behind a Foundation error, else EIO.
static int errno_of(NSError *error)
{
    for (NSError *e = error; e; e = e.userInfo[NSUnderlyingErrorKey])
        if ([e.domain isEqualToString:NSPOSIXErrorDomain])
            return (int)e.code;
    if ([error.domain isEqualToString:NSCocoaErrorDomain]) {
        switch (error.code) {
        case NSFileReadNoSuchFileError:
        case NSFileNoSuchFileError:        return ENOENT;
        case NSFileReadNoPermissionError:
        case NSFileWriteNoPermissionError: return EACCES;
        case NSFileWriteOutOfSpaceError:   return ENOSPC;
        default: break;
        }
    }
    return EIO;
}

NSArray<TermSFTPEntry *> *TermSFTPListLocal(NSURL *folder, NSError **error)
{
    NSArray<NSURLResourceKey> *keys = @[NSURLIsDirectoryKey, NSURLIsSymbolicLinkKey, NSURLIsRegularFileKey,
                                        NSURLFileSizeKey, NSURLContentModificationDateKey, NSURLIsHiddenKey];
    NSError *fsErr = nil;
    NSArray<NSURL *> *urls = [NSFileManager.defaultManager contentsOfDirectoryAtURL:folder
        includingPropertiesForKeys:keys options:0 error:&fsErr];
    if (!urls) {
        if (error)
            *error = TermSFTPLocalError(errno_of(fsErr));
        return nil;
    }
    NSMutableArray *out = [NSMutableArray arrayWithCapacity:urls.count];
    for (NSURL *u in urls) {
        NSDictionary<NSURLResourceKey, id> *v = [u resourceValuesForKeys:keys error:NULL];
        TermSFTPEntryKind kind = TermSFTPEntryOther;
        if ([v[NSURLIsSymbolicLinkKey] boolValue])
            kind = TermSFTPEntryLink;
        else if ([v[NSURLIsDirectoryKey] boolValue])
            kind = TermSFTPEntryFolder;
        else if ([v[NSURLIsRegularFileKey] boolValue])
            kind = TermSFTPEntryFile;
        struct stat st;
        uint32_t perm = lstat(u.fileSystemRepresentation, &st) == 0 ? (uint32_t)st.st_mode : 0;
        NSString *name = u.lastPathComponent;
        [out addObject:[[TermSFTPEntry alloc] initWithName:name kind:kind
                                                      size:kind == TermSFTPEntryFile ? v[NSURLFileSizeKey] : nil
                                                  modified:v[NSURLContentModificationDateKey] permissions:perm
                                                    hidden:[v[NSURLIsHiddenKey] boolValue] || [name hasPrefix:@"."]
                                                 supported:YES]];
    }
    return out;
}

NSArray<TermSFTPEntry *> *TermSFTPSortedEntries(NSArray<TermSFTPEntry *> *entries, BOOL showHidden)
{
    NSMutableArray<TermSFTPEntry *> *kept = [NSMutableArray arrayWithCapacity:entries.count];
    for (TermSFTPEntry *e in entries)
        if (showHidden || !e.hidden)
            [kept addObject:e];
    [kept sortUsingComparator:^NSComparisonResult(TermSFTPEntry *a, TermSFTPEntry *b) {
        BOOL fa = a.kind == TermSFTPEntryFolder, fb = b.kind == TermSFTPEntryFolder;
        if (fa != fb)
            return fa ? NSOrderedAscending : NSOrderedDescending;
        return [a.name localizedStandardCompare:b.name];
    }];
    return kept;
}

static NSString *join_path(NSString *folder, const char *n)
{
    const char *dir = folder.UTF8String;
    if (!dir || !n)
        return nil;
    char out[SFTP_MAX_PATH + 1];
    if (sftp_path_join(dir, (const unsigned char *)n, strlen(n), out, sizeof out) < 0)
        return nil;
    return @(out);
}

NSString *TermSFTPJoinPath(NSString *folder, NSString *name)
{
    return join_path(folder, name.precomposedStringWithCanonicalMapping.UTF8String);
}

NSString *TermSFTPJoinListedPath(NSString *folder, NSString *name)
{
    return join_path(folder, name.UTF8String);
}

NSString *TermSFTPParentPath(NSString *path)
{
    const char *p = path.UTF8String;
    if (!p)
        return nil;
    char out[SFTP_MAX_PATH + 1];
    if (sftp_path_parent(p, out, sizeof out) < 0)
        return nil;
    return @(out);
}

NSString *TermSFTPExpandTilde(NSString *path, NSString *home)
{
    if ([path isEqualToString:@"~"])
        return home;
    if ([path hasPrefix:@"~/"]) {
        NSString *rest = [path substringFromIndex:2];
        if ([home hasSuffix:@"/"])
            return [home stringByAppendingString:rest];
        return rest.length ? [NSString stringWithFormat:@"%@/%@", home, rest] : home;
    }
    return path;
}

NSArray<NSString *> *TermSFTPConflictingNames(NSArray<NSString *> *names, NSArray<NSString *> *existing)
{
    NSMutableSet<NSString *> *have = [NSMutableSet setWithCapacity:existing.count];
    for (NSString *s in existing)
        [have addObject:s.precomposedStringWithCanonicalMapping];
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *n in names)
        if ([have containsObject:n.precomposedStringWithCanonicalMapping])
            [out addObject:n];
    return out;
}

uint32_t TermSFTPDownloadMode(uint32_t remotePermissions, BOOL known)
{
    uint32_t m = known ? (remotePermissions & 0777) : 0644;
    return (m | 0600) & ~(uint32_t)022;
}

NSString *TermSFTPErrorText(NSError *error)
{
    if (!error)
        return @"";
    if (![error.domain isEqualToString:TermSFTPErrorDomain]) {
        if ([error.domain isEqualToString:NSPOSIXErrorDomain])
            return TermSFTPErrorText(TermSFTPLocalError((int)error.code));
        return error.localizedDescription ?: @"";
    }
    switch ((TermSFTPError)error.code) {
    case TermSFTPErrorStatus: {
        unsigned long code = [error.userInfo[TermSFTPStatusCodeKey] unsignedLongValue];
        switch (code) {
        case SFTP_FX_NO_SUCH_FILE:      return NSLocalizedString(@"term.sftp.err.notFound", nil);
        case SFTP_FX_PERMISSION_DENIED: return NSLocalizedString(@"term.sftp.err.permission", nil);
        case SFTP_FX_FAILURE:           return NSLocalizedString(@"term.sftp.err.failure", nil);
        case SFTP_FX_OP_UNSUPPORTED:    return NSLocalizedString(@"term.sftp.err.unsupported", nil);
        default:
            return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.err.server", nil), code];
        }
    }
    case TermSFTPErrorDisconnected:
        return NSLocalizedString(@"term.sftp.err.disconnected", nil);
    case TermSFTPErrorProtocol:
    case TermSFTPErrorNotSFTP:
    case TermSFTPErrorVersion:
        return NSLocalizedString(@"term.sftp.err.protocol", nil);
    case TermSFTPErrorName:
        return NSLocalizedString(@"term.sftp.err.name", nil);
    case TermSFTPErrorExists:
        return NSLocalizedString(@"term.sftp.err.exists", nil);
    case TermSFTPErrorTooMany:
        return NSLocalizedString(@"term.sftp.err.tooMany", nil);
    case TermSFTPErrorCancelled:
        return @"";
    case TermSFTPErrorLocal: {
        int err = errno_of(error.userInfo[NSUnderlyingErrorKey]);
        switch (err) {
        case ENOSPC: return NSLocalizedString(@"term.sftp.err.diskFull", nil);
        case EACCES:
        case EPERM:  return NSLocalizedString(@"term.sftp.err.permission", nil);
        case ENOENT: return NSLocalizedString(@"term.sftp.err.notFound", nil);
        default:
            return [NSString stringWithFormat:NSLocalizedString(@"term.sftp.err.local", nil), (long)err];
        }
    }
    }
    return NSLocalizedString(@"term.sftp.err.protocol", nil);
}
