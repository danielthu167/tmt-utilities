// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SweepScanner.h"

#import "SweepFinder.h"

@implementation SweepApp

- (instancetype)initWithURL:(NSURL *)url name:(NSString *)name bundleID:(NSString *)bundleID isProtected:(BOOL)isProtected
{
    if ((self = [super init])) {
        _url = url;
        _name = [name copy];
        _bundleID = [bundleID copy];
        _protected_ = isProtected;
        _size = -1;
    }
    return self;
}

@end

@implementation SweepItem

- (instancetype)initWithKind:(SweepItemKind)kind systemKind:(SweepSysKind)systemKind url:(nullable NSURL *)url match:(SweepMatch)match
{
    if ((self = [super init])) {
        _kind = kind;
        _systemKind = systemKind;
        _url = url;
        _match = match;
        _size = -1;
        switch (kind) {
        case SweepItemKindAppBundle:
            _checked = YES;
            break;
        case SweepItemKindFile:
            _checked = sweep_match_is_default_checked(match) != 0;
            break;
        case SweepItemKindSystem:
            _checked = sweep_sys_default_checked(systemKind, match) != 0;
            break;
        case SweepItemKindHeader:
            _checked = NO;
            break;
        }
    }
    return self;
}

- (instancetype)initWithURL:(NSURL *)url match:(SweepMatch)match isAppBundle:(BOOL)isAppBundle
{
    return [self initWithKind:isAppBundle ? SweepItemKindAppBundle : SweepItemKindFile
                   systemKind:SWEEP_SYS_COUNT url:url match:match];
}

+ (instancetype)headerItem
{
    return [[self alloc] initWithKind:SweepItemKindHeader systemKind:SWEEP_SYS_COUNT url:nil match:SWEEP_MATCH_NONE];
}

+ (instancetype)systemItemWithKind:(SweepSysKind)kind url:(NSURL *)url match:(SweepMatch)match
{
    return [[self alloc] initWithKind:SweepItemKindSystem systemKind:kind url:url match:match];
}

- (BOOL)isAppBundle
{
    return _kind == SweepItemKindAppBundle;
}

- (BOOL)isSelectable
{
    switch (_kind) {
    case SweepItemKindAppBundle:
    case SweepItemKindFile:
        return !_needsPermission;
    case SweepItemKindSystem:
        return sweep_sys_is_selectable(_systemKind) != 0;
    case SweepItemKindHeader:
        return NO;
    }
    return NO;
}

- (BOOL)inSelectAll
{
    if (!self.isSelectable || _sharedWith)
        return NO;
    return _kind == SweepItemKindSystem ? sweep_sys_in_select_all(_systemKind, _match) != 0 : YES;
}

@end

static NSString *SweepLibraryPath(void)
{
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library"];
}

static NSString *SweepRootPath(SweepRoot root)
{
    return [SweepLibraryPath() stringByAppendingPathComponent:@(sweep_root_dir(root))];
}

SweepApp *SweepAppAtURL(NSURL *url)
{
    if (![url.pathExtension isEqualToString:@"app"])
        return nil;
    NSBundle *bundle = [NSBundle bundleWithURL:url];
    if (!bundle)
        return nil;
    NSString *bundleID = bundle.bundleIdentifier ?: @"";
    // Non-localized name: leftovers are named after CFBundleName / the bundle file name.
    NSString *name = [bundle objectForInfoDictionaryKey:@"CFBundleName"];
    if (![name isKindOfClass:NSString.class] || name.length == 0)
        name = url.lastPathComponent.stringByDeletingPathExtension;
    BOOL isProtected = sweep_app_is_protected(bundleID.UTF8String, url.path.fileSystemRepresentation,
                                              NSBundle.mainBundle.bundleIdentifier.UTF8String) != 0;
    return [[SweepApp alloc] initWithURL:url name:name bundleID:bundleID isProtected:isProtected];
}

NSArray<SweepApp *> *SweepListApplications(void)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    NSArray<NSString *> *dirs = @[ @"/Applications", [NSHomeDirectory() stringByAppendingPathComponent:@"Applications"] ];
    NSMutableArray<SweepApp *> *apps = [NSMutableArray array];
    for (NSString *dir in dirs) {
        for (NSString *entry in [fm contentsOfDirectoryAtPath:dir error:NULL]) {
            if (![entry.pathExtension isEqualToString:@"app"])
                continue;
            SweepApp *app = SweepAppAtURL([NSURL fileURLWithPath:[dir stringByAppendingPathComponent:entry]]);
            if (app)
                [apps addObject:app];
        }
    }
    [apps sortUsingComparator:^NSComparisonResult(SweepApp *a, SweepApp *b) {
        return [a.name localizedStandardCompare:b.name];
    }];
    return apps;
}

long long SweepMeasure(NSURL *url, BOOL *denied)
{
    NSFileManager *fm = NSFileManager.defaultManager;
    __block BOOL permission = NO;
    if (denied)
        *denied = NO;
    NSDictionary *top = [fm attributesOfItemAtPath:url.path error:NULL];
    if (!top)
        return -1;
    long long total = (long long)top.fileSize;
    if ([top.fileType isEqualToString:NSFileTypeDirectory]) {
        NSDirectoryEnumerator *e = [fm enumeratorAtURL:url
                            includingPropertiesForKeys:@[ NSURLTotalFileAllocatedSizeKey, NSURLIsSymbolicLinkKey ]
                                               options:0
                                          errorHandler:^BOOL(NSURL *failed, NSError *error) {
                                              (void)failed;
                                              // Only real permission errors (TCC / file modes), not
                                              // races such as an item vanishing mid-scan.
                                              if (SweepErrorIsPermission(error))
                                                  permission = YES;
                                              return YES;
                                          }];
        for (NSURL *child in e) {
            NSNumber *isLink = nil, *size = nil;
            [child getResourceValue:&isLink forKey:NSURLIsSymbolicLinkKey error:NULL];
            if (isLink.boolValue)
                continue;
            [child getResourceValue:&size forKey:NSURLTotalFileAllocatedSizeKey error:NULL];
            total += size.longLongValue;
        }
    }
    if (denied)
        *denied = permission;
    return total;
}

NSArray<SweepItem *> *SweepFindItems(SweepApp *app, BOOL includeConsentRoots, SweepSignature *signature,
                                     NSArray<NSString *> *embeddedIDs, NSDictionary<NSString *, NSString *> *sharedGroups,
                                     NSArray<NSString *> *others)
{
    NSMutableArray<SweepItem *> *items = [NSMutableArray array];
    [items addObject:[[SweepItem alloc] initWithURL:app.url match:SWEEP_MATCH_NONE isAppBundle:YES]];
    if (app.bundleID.length == 0)
        return items;

    NSFileManager *fm = NSFileManager.defaultManager;
    for (int r = 0; r < SWEEP_ROOT_COUNT; r++) {
        if (!includeConsentRoots && sweep_root_needs_consent((SweepRoot)r))
            continue;
        if (r == SWEEP_ROOT_LAUNCH_AGENTS)
            continue; // system rows: the job is stopped before its plist goes to the Trash
        NSString *root = SweepRootPath((SweepRoot)r);
        if (!sweep_root_path_is_safe(root.fileSystemRepresentation))
            continue;
        for (NSString *entry in [fm contentsOfDirectoryAtPath:root error:NULL]) {
            const char *name = entry.fileSystemRepresentation;
            SweepMatch match = sweep_classify((SweepRoot)r, name, app.bundleID.UTF8String, app.name.UTF8String);
            // "<id>.<more>" can be another installed app (com.vendor.app.pro next to
            // com.vendor.app): its data is never a leftover of this one.
            if (match == SWEEP_MATCH_PREFIX || match == SWEEP_MATCH_GROUP) {
                for (NSString *other in others) {
                    if (sweep_entry_is_claimed_by((SweepRoot)r, name, app.bundleID.UTF8String, other.UTF8String)) {
                        match = SWEEP_MATCH_NONE;
                        break;
                    }
                }
            }
            for (NSString *embedded in embeddedIDs)
                match = sweep_match_stronger(match, sweep_classify_embedded((SweepRoot)r, name, embedded.UTF8String));
            NSString *sharedWith = nil;
            for (NSString *group in signature.groups) {
                if (sweep_classify_group((SweepRoot)r, name, group.UTF8String) == SWEEP_MATCH_NONE)
                    continue;
                match = SWEEP_MATCH_GROUP;
                sharedWith = sharedGroups[group];
            }
            if (match == SWEEP_MATCH_NONE)
                continue;
            NSURL *url = [NSURL fileURLWithPath:[root stringByAppendingPathComponent:entry]];
            SweepItem *item = [[SweepItem alloc] initWithURL:url match:match isAppBundle:NO];
            if (sharedWith) {
                item.sharedWith = sharedWith;
                item.checked = NO;
            }
            [items addObject:item];
        }
    }
    return items;
}

BOOL SweepItemStillRemovable(SweepItem *item)
{
    if (item.isAppBundle) {
        // Dropped apps can come from anywhere: re-derive protection right before recycling,
        // and never follow a symlinked bundle.
        NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:item.url.path error:NULL];
        if (!attrs || [attrs.fileType isEqualToString:NSFileTypeSymbolicLink])
            return NO;
        SweepApp *app = SweepAppAtURL(item.url);
        return app && !app.isProtected;
    }
    BOOL fileRow = item.kind == SweepItemKindFile ||
                   (item.kind == SweepItemKindSystem && item.systemKind == SWEEP_SYS_LAUNCH_USER);
    if (!fileRow || !item.url)
        return NO;
    NSString *path = item.url.path;
    NSString *parent = path.stringByDeletingLastPathComponent;
    BOOL underRoot = NO;
    for (int r = 0; r < SWEEP_ROOT_COUNT && !underRoot; r++)
        underRoot = [parent isEqualToString:SweepRootPath((SweepRoot)r)];
    if (!underRoot)
        return NO; // must sit directly under one of the allowlisted roots
    NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:path error:NULL]; // lstat
    if (!attrs)
        return NO;
    int isSymlink = [attrs.fileType isEqualToString:NSFileTypeSymbolicLink];
    return sweep_item_is_removable(parent.fileSystemRepresentation, path.lastPathComponent.fileSystemRepresentation,
                                   isSymlink, item.match) != 0;
}
