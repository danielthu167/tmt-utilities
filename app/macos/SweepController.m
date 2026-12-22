// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "SweepController.h"

#import <ServiceManagement/ServiceManagement.h>
#import <os/log.h>

#import "AppSettings.h"
#import "SweepFinder.h"
#import "SweepScanner.h"
#import "SweepSystem.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"

#include <stdlib.h>

static const CGFloat kAppsMinHeight = 96.0;
static const CGFloat kItemsMinHeight = 120.0;
static const NSTimeInterval kQuitPollInterval = 0.25;
static const NSInteger kQuitPollTicks = 20; // 5 s
static NSString *const kAppCell = @"sweep.app";
static NSString *const kItemCell = @"sweep.item";
static NSString *const kHeaderCell = @"sweep.header";
static NSString *const kActionCell = @"sweep.action";
static const CGFloat kItemRowHeight = 38.0;
static const CGFloat kHeaderRowHeight = 28.0;
static NSString *const kNotificationsPane = @"x-apple.systempreferences:com.apple.preference.notifications";
static NSString *const kMenuBarPane = @"x-apple.systempreferences:com.apple.ControlCenter-Settings.extension";
static NSString *const kVPNPane = @"x-apple.systempreferences:com.apple.NetworkExtensionSettingsUI.NESettingsUIExtension";
static NSString *const kNetworkPane = @"x-apple.systempreferences:com.apple.Network-Settings.extension";
static NSString *const kContainers = @"sweep.containers";   // absent until the user chose

static NSString *SweepSizeText(long long bytes)
{
    if (bytes < 0)
        return @"…";
    return [NSByteCountFormatter stringFromByteCount:bytes countStyle:NSByteCountFormatterCountStyleFile];
}

static NSString *SweepBullets(NSArray<NSString *> *lines)
{
    NSMutableArray<NSString *> *out = [NSMutableArray arrayWithCapacity:lines.count];
    for (NSString *line in lines)
        [out addObject:[@"• " stringByAppendingString:line]];
    return [out componentsJoinedByString:@"\n"];
}

/// Leftovers are shown relative to ~/Library ("Caches/com.foo.app"); the app
/// bundle keeps its full path.
static NSString *_Nullable SweepLibraryRelative(NSURL *_Nullable url)
{
    NSString *library = [[NSHomeDirectory() stringByAppendingPathComponent:@"Library"] stringByAppendingString:@"/"];
    NSString *path = url.path;
    return [path hasPrefix:library] ? [path substringFromIndex:library.length] : nil;
}

static NSString *SweepItemTitle(SweepItem *item)
{
    NSString *relative = item.isAppBundle ? nil : SweepLibraryRelative(item.url);
    return relative ?: item.url.path.stringByAbbreviatingWithTildeInPath;
}

/// Items under ~/Library/Containers or Group Containers: only Full Disk Access lets us remove
/// another app's sandbox data.
static BOOL SweepNeedsFullDisk(NSURL *_Nullable url)
{
    NSString *parent = url.path.stringByDeletingLastPathComponent;
    NSString *library = [NSHomeDirectory() stringByAppendingPathComponent:@"Library"];
    for (SweepRoot root = SWEEP_ROOT_CONTAINERS; root < SWEEP_ROOT_COUNT; root++) {
        if (sweep_root_needs_consent(root) && [parent isEqualToString:[library stringByAppendingPathComponent:@(sweep_root_dir(root))]])
            return YES;
    }
    return NO;
}

/// One failed removal step: the item's ~/Library-relative path is public, anything else private.
static void SweepLogFailure(const char *step, NSURL *_Nullable url, NSError *_Nullable error)
{
    static os_log_t log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        log = os_log_create((NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities").UTF8String, "sweep");
    });
    NSError *posix = [error.domain isEqualToString:NSPOSIXErrorDomain] ? error : error.userInfo[NSUnderlyingErrorKey];
    long posixCode = [posix.domain isEqualToString:NSPOSIXErrorDomain] ? (long)posix.code : 0;
    long code = (long)error.code;
    NSString *relative = SweepLibraryRelative(url);
    if (relative)
        os_log_error(log, "%{public}s failed: %{public}@ (error %ld, posix %ld)", step, relative, code, posixCode);
    else
        os_log_error(log, "%{public}s failed: %@ (error %ld, posix %ld)", step, url.path ?: @"", code, posixCode);
}

/// C view of strings for the sweep-core list checks; the array keeps the strings alive.
static const char **SweepCStrings(NSArray<NSString *> *strings)
{
    const char **list = calloc(strings.count ? strings.count : 1, sizeof *list);
    for (NSUInteger i = 0; list && i < strings.count; i++)
        list[i] = strings[i].UTF8String;
    return list;
}

/// Other installed apps (from the ownership index) that declare one of the target's app
/// groups: group → that app's name.
static NSDictionary<NSString *, NSString *> *SweepSharedGroups(SweepSignature *signature,
                                                               NSDictionary<NSString *, SweepSignature *> *ownership,
                                                               NSDictionary<NSString *, NSString *> *names,
                                                               NSString *targetPath)
{
    NSMutableDictionary<NSString *, NSString *> *shared = [NSMutableDictionary dictionary];
    if (signature.groups.count == 0)
        return shared;
    for (NSString *path in ownership) {
        NSArray<NSString *> *groups = ownership[path].groups;
        if ([path isEqualToString:targetPath] || groups.count == 0)
            continue;
        const char **list = SweepCStrings(groups);
        if (!list)
            continue;
        for (NSString *group in signature.groups) {
            if (!shared[group] && sweep_group_is_shared(group.UTF8String, list, (unsigned)groups.count))
                shared[group] = names[path] ?: path.lastPathComponent.stringByDeletingPathExtension;
        }
        free(list);
    }
    return shared;
}

/// The target's embedded extension / login-item ids that are its own: accepted by sweep-core
/// against the other listed apps' ids, and embedded by no other installed app.
static NSArray<NSString *> *SweepOwnedEmbeddedIDs(SweepSignature *signature,
                                                  NSDictionary<NSString *, SweepSignature *> *ownership,
                                                  NSString *targetPath, NSArray<NSString *> *otherIDs)
{
    if (signature.embeddedIDs.count == 0)
        return @[];
    NSMutableArray<NSString *> *embeddedByOthers = [NSMutableArray array];
    for (NSString *path in ownership) {
        if (![path isEqualToString:targetPath])
            [embeddedByOthers addObjectsFromArray:ownership[path].embeddedIDs];
    }
    const char **others = SweepCStrings(otherIDs);
    const char **embedded = SweepCStrings(embeddedByOthers);
    NSMutableArray<NSString *> *owned = [NSMutableArray array];
    if (others && embedded) {
        for (NSString *candidate in signature.embeddedIDs) {
            const char *c = candidate.UTF8String;
            // Same two-way rule against ids other apps embed (equal, child or parent).
            if (sweep_embedded_id_is_accepted(c, others, (unsigned)otherIDs.count) &&
                sweep_embedded_id_is_accepted(c, embedded, (unsigned)embeddedByOthers.count))
                [owned addObject:candidate];
        }
    }
    free(others);
    free(embedded);
    return owned;
}

static NSModalResponse SweepRunAlert(NSAlert *alert)
{
    [NSApp activateIgnoringOtherApps:YES];
    return [alert runModal];
}

static BOOL SweepIsSystem(SweepItem *item, SweepSysKind kind)
{
    return item.kind == SweepItemKindSystem && item.systemKind == kind;
}

/// Rows the confirmation lists as recoverable from the Trash: the .app, leftovers, user launch plists.
static BOOL SweepGoesToTrash(SweepItem *item)
{
    return item.kind == SweepItemKindAppBundle || item.kind == SweepItemKindFile ||
           SweepIsSystem(item, SWEEP_SYS_LAUNCH_USER);
}

/// Rows drawn with a trailing button: admin launch plists (Show in Finder) and guides.
static BOOL SweepHasAction(SweepItem *item)
{
    return SweepIsSystem(item, SWEEP_SYS_LAUNCH_ADMIN) || SweepIsSystem(item, SWEEP_SYS_GUIDE);
}

/// Bundle ids of the other listed apps: sweep-core never lets the target claim their items.
static NSArray<NSString *> *SweepOtherIDs(NSArray<SweepApp *> *apps, NSString *bundleID)
{
    NSMutableArray<NSString *> *others = [NSMutableArray array];
    for (SweepApp *app in apps) {
        if (app.bundleID.length > 0 && ![app.bundleID isEqualToString:bundleID])
            [others addObject:app.bundleID];
    }
    return others;
}

static void SweepOpenGuide(SweepGuide guide, NSString *bundleID)
{
    NSWorkspace *ws = NSWorkspace.sharedWorkspace;
    switch (guide) {
    case SweepGuideLoginItems:
        [SMAppService openSystemSettingsLoginItems];
        break;
    case SweepGuideNotifications: {
        NSURL *withID = sweep_bundle_id_is_valid(bundleID.UTF8String)
            ? [NSURL URLWithString:[NSString stringWithFormat:@"%@?id=%@", kNotificationsPane, bundleID]]
            : nil;
        if (!withID || ![ws openURL:withID])
            [ws openURL:[NSURL URLWithString:kNotificationsPane]];
        break;
    }
    case SweepGuideMenuBar:
        [ws openURL:[NSURL URLWithString:kMenuBarPane]];
        break;
    case SweepGuideVPN:
        if (![ws openURL:[NSURL URLWithString:kVPNPane]])
            [ws openURL:[NSURL URLWithString:kNetworkPane]];
        break;
    case SweepGuideNone:
        break;
    }
}

/// Borderless, see-through list that takes the free height of its card.
static NSScrollView *SweepScroll(NSTableView *table, CGFloat minHeight)
{
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"main"];
    column.resizingMask = NSTableColumnAutoresizingMask;
    [table addTableColumn:column];
    table.headerView = nil;
    table.style = NSTableViewStylePlain;
    table.backgroundColor = NSColor.clearColor;
    table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.documentView = table;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSNoBorder;
    scroll.drawsBackground = NO;
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:minHeight].active = YES;
    [scroll setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationVertical];
    return scroll;
}

/// What one removal did, collected on the work queue and shown on main.
@interface SweepRemoval : NSObject
@property (nonatomic, readonly) NSMutableArray<NSString *> *skipped;
@property (nonatomic, readonly) NSMutableArray<NSString *> *failed;         // other causes
@property (nonatomic, readonly) NSMutableArray<NSString *> *failedAdmin;    // EACCES / EPERM
@property (nonatomic, readonly) NSMutableArray<NSString *> *failedFullDisk; // EPERM under Containers
@property (nonatomic, readonly) NSMutableArray<NSString *> *kept;           // skipped: no Full Disk Access
@property (nonatomic, readonly) NSMutableArray<NSString *> *running;   // labels or plist names
@property (nonatomic, readonly) NSMutableArray<NSString *> *keychain;  // services
@property (nonatomic, copy) NSArray<NSURL *> *admin;
@property (nonatomic) BOOL privacyFailed;
@property (nonatomic) BOOL recycled;
@property (nonatomic) BOOL bundleAttempted;
@property (nonatomic) BOOL removedAny;
@property (nonatomic) BOOL automationDenied;
@property (nonatomic) BOOL vpn;
@property (nonatomic, copy, nullable) NSString *bundleCause; // string key: why the .app stayed
@end

@implementation SweepRemoval

- (instancetype)init
{
    if ((self = [super init])) {
        _skipped = [NSMutableArray array];
        _failed = [NSMutableArray array];
        _failedAdmin = [NSMutableArray array];
        _failedFullDisk = [NSMutableArray array];
        _kept = [NSMutableArray array];
        _running = [NSMutableArray array];
        _keychain = [NSMutableArray array];
        _admin = @[];
    }
    return self;
}

@end

@implementation SweepController {
    NSArray<SweepApp *> *_apps;
    NSDictionary<NSString *, SweepSignature *> *_ownership; // app path → signature, per list load
    NSArray<SweepApp *> *_filtered;
    SweepApp *_selected;
    NSArray<SweepItem *> *_items;
    dispatch_queue_t _queue;      // leftovers scan (serial)
    dispatch_queue_t _sizeQueue;  // app sizes (serial, may run long)
    NSUInteger _generation;       // bumped per leftovers scan; stale results are dropped
    NSUInteger _listGeneration;   // bumped per app list scan
    BOOL _busy;                   // a removal is running
    BOOL _askingContainers;       // the first-scan Containers question is on screen
    NSTimer *_quitTimer;
    NSInteger _quitTicks;

    NSStackView *_view;
    NSSearchField *_search;
    NSTableView *_appsTable, *_itemsTable;
    NSTextField *_status, *_total, *_summary;
    NSButton *_permissionButton, *_trashButton, *_selectAll;
}

- (instancetype)init
{
    if ((self = [super init])) {
        _apps = @[];
        _ownership = @{};
        _filtered = @[];
        _items = @[];
        _queue = dispatch_queue_create("com.tmt.utilities.sweep", DISPATCH_QUEUE_SERIAL);
        _sizeQueue = dispatch_queue_create("com.tmt.utilities.sweep.size", DISPATCH_QUEUE_SERIAL);
    }
    return self;
}

- (void)dealloc
{
    [_quitTimer invalidate];
}

#pragma mark - TMTSettingsSection

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"sweep.section", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"trash" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (BOOL)sectionFillsHeight
{
    return YES;
}

- (NSView *)sectionView
{
    if (_view)
        return _view;
    _view = TMTSectionStack();
    _view.spacing = 16;
    _view.alignment = NSLayoutAttributeWidth;
    TMTStackAddFullWidth(_view, [self header]);

    _search = [[NSSearchField alloc] init];
    _search.placeholderString = NSLocalizedString(@"sweep.search", nil);
    _search.delegate = self;

    _appsTable = [[NSTableView alloc] init];
    _appsTable.dataSource = self;
    _appsTable.delegate = self;
    _appsTable.rowHeight = 24;
    [_appsTable registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    NSScrollView *appsScroll = SweepScroll(_appsTable, kAppsMinHeight);

    NSTextField *drop = TMTThemeLabel(NSLocalizedString(@"sweep.drop", nil), NSFont.smallSystemFontSize,
                                      NSFontWeightRegular, TMTTheme.textSecondary);
    TMTStackAddFullWidth(_view, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"sweep.card.apps", nil)),
        _search, appsScroll, drop,
    ]));

    // Header row above the leftovers: app name, selected total and the action,
    // so the button stays visible however short the window is.
    _status = TMTThemeLabel(NSLocalizedString(@"sweep.pick", nil), NSFont.systemFontSize,
                         NSFontWeightRegular, TMTTheme.textSecondary);
    _total = TMTThemeLabel(@"", NSFont.systemFontSize, NSFontWeightRegular, TMTTheme.textSecondary);
    [_total setContentCompressionResistancePriority:NSLayoutPriorityRequired
                                     forOrientation:NSLayoutConstraintOrientationHorizontal];
    _trashButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"sweep.trash", nil)
                                              target:self action:@selector(moveToTrash:)];
    _trashButton.keyEquivalent = @"\r";
    NSView *spacer = [[NSView alloc] init];
    [spacer setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *header = [NSStackView stackViewWithViews:@[ _status, spacer, _total, _trashButton ]];
    header.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    header.spacing = 8;

    _selectAll = [NSButton checkboxWithTitle:NSLocalizedString(@"sweep.selectAll", nil)
                                      target:self action:@selector(toggleAll:)];
    _selectAll.allowsMixedState = YES;
    TMTThemeTint(_selectAll);

    _itemsTable = [[NSTableView alloc] init];
    _itemsTable.dataSource = self;
    _itemsTable.delegate = self;
    _itemsTable.rowHeight = kItemRowHeight;
    _itemsTable.floatsGroupRows = NO; // the system group header scrolls with its rows
    _itemsTable.target = self;
    _itemsTable.doubleAction = @selector(revealItem:);
    NSMenu *itemMenu = [[NSMenu alloc] init];
    [itemMenu addItemWithTitle:NSLocalizedString(@"sweep.reveal", nil) action:@selector(revealItem:) keyEquivalent:@""].target = self;
    _itemsTable.menu = itemMenu;
    _itemsTable.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    NSScrollView *itemsScroll = SweepScroll(_itemsTable, kItemsMinHeight);

    _permissionButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"sweep.permission.open", nil)
                                                 target:self action:@selector(openFullDiskAccess:)];
    // Natural width: the card stack would otherwise stretch the button.
    NSStackView *permissionRow = [NSStackView stackViewWithViews:@[ _permissionButton ]];
    TMTStackAddFullWidth(_view, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"sweep.card.leftovers", nil)),
        header, _selectAll, itemsScroll, permissionRow,
    ]));
    // Leftovers get the larger share of the free height; the minimums above still hold.
    NSLayoutConstraint *share = [itemsScroll.heightAnchor constraintEqualToAnchor:appsScroll.heightAnchor multiplier:1.6];
    share.priority = NSLayoutPriorityDefaultHigh;
    share.active = YES;

    [self updateFooter];
    [self updateSummary];
    return _view;
}

/// Trash symbol with an accent glow, the module name and the app count / total size.
- (NSView *)header
{
    _summary = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);
    return TMTThemeSectionHeader(@"trash", NSLocalizedString(@"sweep.section", nil), _summary);
}

- (void)updateSummary
{
    long long total = 0;
    BOOL sized = YES;
    for (SweepApp *app in _apps) {
        if (app.size < 0)
            sized = NO;
        else
            total += app.size;
    }
    unsigned long count = (unsigned long)_apps.count;
    _summary.stringValue = sized ? [NSString stringWithFormat:NSLocalizedString(@"sweep.summary", nil), count, SweepSizeText(total)]
                                 : [NSString stringWithFormat:NSLocalizedString(@"sweep.summary.count", nil), count];
}

- (void)refreshSection
{
    NSUInteger generation = ++_listGeneration;
    dispatch_async(_queue, ^{
        NSArray<SweepApp *> *apps = SweepListApplications();
        // Read every app's signature once per list load (cached by path + date), not per selection.
        NSMutableArray<NSURL *> *urls = [NSMutableArray arrayWithCapacity:apps.count];
        for (SweepApp *listed in apps) {
            if (listed.url)
                [urls addObject:listed.url];
        }
        NSDictionary<NSString *, SweepSignature *> *ownership = SweepBuildOwnershipIndex(urls);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (generation != self->_listGeneration)
                return;
            self->_ownership = ownership;
            [self setApps:apps];
            [self measureApps:apps generation:generation];
        });
    });
}

#pragma mark - App list

- (void)setApps:(NSArray<SweepApp *> *)apps
{
    _apps = apps;
    [self applyFilter];
    [self updateSummary];
}

- (void)applyFilter
{
    NSString *query = _search.stringValue;
    if (query.length == 0) {
        _filtered = _apps;
    } else {
        NSPredicate *match = [NSPredicate predicateWithBlock:^BOOL(SweepApp *app, NSDictionary *bindings) {
            (void)bindings;
            return [app.name localizedCaseInsensitiveContainsString:query];
        }];
        _filtered = [_apps filteredArrayUsingPredicate:match];
    }
    [_appsTable reloadData];
    NSUInteger row = _selected ? [_filtered indexOfObjectIdenticalTo:_selected] : NSNotFound;
    if (row != NSNotFound)
        [_appsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
}

- (void)measureApps:(NSArray<SweepApp *> *)apps generation:(NSUInteger)generation
{
    for (SweepApp *app in apps) {
        dispatch_async(_sizeQueue, ^{
            if (generation != self->_listGeneration)
                return; // a newer list replaced this one (reading the counter racily only skips work)
            long long size = SweepMeasure(app.url, NULL);
            dispatch_async(dispatch_get_main_queue(), ^{
                app.size = size;
                NSUInteger row = [self->_filtered indexOfObjectIdenticalTo:app];
                if (row != NSNotFound)
                    [self->_appsTable reloadDataForRowIndexes:[NSIndexSet indexSetWithIndex:row]
                                                columnIndexes:[NSIndexSet indexSetWithIndex:0]];
            });
        });
    }
    // Runs after every size above (serial queue): re-sort once, largest first,
    // instead of reshuffling the list while sizes trickle in.
    dispatch_async(_sizeQueue, ^{
        dispatch_async(dispatch_get_main_queue(), ^{
            if (generation == self->_listGeneration)
                [self setApps:[self->_apps sortedArrayUsingComparator:^NSComparisonResult(SweepApp *a, SweepApp *b) {
                    if (a.size != b.size)
                        return a.size > b.size ? NSOrderedAscending : NSOrderedDescending;
                    return [a.name localizedStandardCompare:b.name];
                }]];
        });
    });
}

- (void)controlTextDidChange:(NSNotification *)notification
{
    (void)notification;
    [self applyFilter];
}

- (void)selectApp:(nullable SweepApp *)app
{
    _selected = app;
    _items = @[];
    NSUInteger generation = ++_generation;
    [self reloadItems];
    if (!app)
        return;
    if (app.isProtected) {
        _status.stringValue = [NSString stringWithFormat:NSLocalizedString(@"sweep.protected", nil), app.name];
        [self updateFooter];
        return;
    }
    _status.stringValue = app.name;
    // runModal keeps the main queue running: a selection made while the question is up
    // waits for the answer instead of stacking a second alert.
    if (_askingContainers)
        return;
    BOOL containers = [self containersAllowed];
    if (generation != _generation) {
        [self selectApp:_selected];   // another app was picked meanwhile: scan that one
        return;
    }
    NSString *selfID = NSBundle.mainBundle.bundleIdentifier;
    NSArray<NSString *> *others = SweepOtherIDs(_apps, app.bundleID);
    NSDictionary<NSString *, SweepSignature *> *ownership = _ownership;
    NSMutableDictionary<NSString *, NSString *> *names = [NSMutableDictionary dictionaryWithCapacity:_apps.count];
    for (SweepApp *listed in _apps) {
        NSString *path = listed.url.URLByStandardizingPath.path;
        if (path)
            names[path] = listed.name;
    }
    dispatch_async(_queue, ^{
        NSString *targetPath = app.url.URLByStandardizingPath.path ?: @"";
        SweepSignature *signature = ownership[targetPath] ?: SweepReadSignature(app.url);
        NSArray<SweepItem *> *items =
            SweepFindItems(app, containers, signature, SweepOwnedEmbeddedIDs(signature, ownership, targetPath, others),
                           SweepSharedGroups(signature, ownership, names, targetPath), others);
        for (SweepItem *item in items) {
            BOOL denied = NO;
            item.size = SweepMeasure(item.url, &denied);
            if (!item.isAppBundle && denied && item.size <= 0) {
                item.needsPermission = YES;
                item.checked = NO;
            }
        }
        // The .app first, then leftovers largest first.
        NSArray<SweepItem *> *sorted = [items sortedArrayUsingComparator:^NSComparisonResult(SweepItem *a, SweepItem *b) {
            if (a.isAppBundle != b.isAppBundle)
                return a.isAppBundle ? NSOrderedAscending : NSOrderedDescending;
            if (a.size != b.size)
                return a.size > b.size ? NSOrderedAscending : NSOrderedDescending;
            return [a.url.path compare:b.url.path];
        }];
        // Then the system group, in its own order (header, privacy, launch, keychain, guides).
        NSArray<SweepItem *> *system = SweepFindSystemItems(app, selfID, others);
        if (signature.networkExtension && system.count > 0) {
            SweepItem *vpn = [SweepItem systemItemWithKind:SWEEP_SYS_GUIDE url:nil match:SWEEP_MATCH_NONE];
            vpn.guide = SweepGuideVPN;
            system = [system arrayByAddingObject:vpn];
        }
        for (SweepItem *item in system) {
            if (SweepIsSystem(item, SWEEP_SYS_LAUNCH_USER) || SweepIsSystem(item, SWEEP_SYS_LAUNCH_ADMIN))
                item.size = SweepMeasure(item.url, NULL);
        }
        NSArray<SweepItem *> *all = [sorted arrayByAddingObjectsFromArray:system];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (generation != self->_generation)
                return;
            self->_items = all;
            [self reloadItems];
        });
    });
}

- (void)reloadItems
{
    if (!_selected)
        _status.stringValue = NSLocalizedString(@"sweep.pick", nil);
    [_itemsTable reloadData];
    [self updateFooter];
}

- (void)updateFooter
{
    long long total = 0;
    BOOL anyChecked = NO, anyDenied = NO;
    // Select all counts only the rows it ticks (never keychain or unselectable rows).
    NSUInteger inSelectAll = 0, checkedInSelectAll = 0;
    for (SweepItem *item in _items) {
        anyDenied |= item.needsPermission;
        if (item.inSelectAll) {
            inSelectAll++;
            if (item.checked)
                checkedInSelectAll++;
        }
        if (!item.checked || !item.isSelectable)
            continue;
        anyChecked = YES;
        if (item.size > 0)
            total += item.size;
    }
    _selectAll.hidden = inSelectAll == 0 || _selected.isProtected;
    _selectAll.state = checkedInSelectAll == 0 ? NSControlStateValueOff
                     : checkedInSelectAll == inSelectAll ? NSControlStateValueOn : NSControlStateValueMixed;
    _total.stringValue = anyChecked ? [NSString stringWithFormat:NSLocalizedString(@"sweep.total", nil), SweepSizeText(total)] : @"";
    _permissionButton.superview.hidden = !anyDenied;
    _trashButton.enabled = _selected && !_selected.isProtected && anyChecked && !_busy;
}

#pragma mark - Table data

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView
{
    return (NSInteger)(tableView == _appsTable ? _filtered.count : _items.count);
}

- (NSTableCellView *)appCellInTable:(NSTableView *)table
{
    NSTableCellView *cell = [table makeViewWithIdentifier:kAppCell owner:self];
    if (cell)
        return cell;
    cell = [[NSTableCellView alloc] init];
    cell.identifier = kAppCell;
    NSImageView *icon = [[NSImageView alloc] init];
    NSTextField *name = [NSTextField labelWithString:@""];
    NSTextField *size = [NSTextField labelWithString:@""];
    size.tag = 1;
    size.textColor = TMTTheme.textSecondary;
    size.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.smallSystemFontSize weight:NSFontWeightRegular];
    name.lineBreakMode = NSLineBreakByTruncatingTail;
    for (NSView *v in @[ icon, name, size ]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [cell addSubview:v];
    }
    cell.imageView = icon;
    cell.textField = name;
    [size setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [NSLayoutConstraint activateConstraints:@[
        [icon.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
        [icon.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        [icon.widthAnchor constraintEqualToConstant:18],
        [icon.heightAnchor constraintEqualToConstant:18],
        [name.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:6],
        [name.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        [size.leadingAnchor constraintGreaterThanOrEqualToAnchor:name.trailingAnchor constant:8],
        [size.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-4],
        [size.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
    ]];
    return cell;
}

- (NSView *)itemCellInTable:(NSTableView *)table
{
    NSTableCellView *cell = [table makeViewWithIdentifier:kItemCell owner:self];
    if (cell)
        return cell;
    cell = [[NSTableCellView alloc] init];
    cell.identifier = kItemCell;
    NSButton *box = [NSButton checkboxWithTitle:@"" target:self action:@selector(toggleItem:)];
    NSTextField *path = [NSTextField labelWithString:@""];
    NSTextField *note = [NSTextField labelWithString:@""];
    NSTextField *size = [NSTextField labelWithString:@""];
    box.tag = 1;
    note.tag = 2;
    size.tag = 3;
    path.tag = 4;
    // One line, truncated in the middle so both the root and the distinguishing
    // end of a bundle id stay visible; the tooltip has the full path.
    path.lineBreakMode = NSLineBreakByTruncatingMiddle;
    note.textColor = NSColor.systemOrangeColor;
    note.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    size.textColor = TMTTheme.textSecondary;
    size.font = [NSFont monospacedDigitSystemFontOfSize:NSFont.smallSystemFontSize weight:NSFontWeightRegular];
    for (NSView *v in @[ box, path, note, size ]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [cell addSubview:v];
    }
    [path setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    // Path next to the checkbox; size + match note below it.
    [NSLayoutConstraint activateConstraints:@[
        // An empty-title checkbox still reserves title room; pin its width so the
        // path sits right next to the box.
        [box.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
        [box.widthAnchor constraintEqualToConstant:18],
        [box.firstBaselineAnchor constraintEqualToAnchor:path.firstBaselineAnchor],
        [path.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:24],
        [path.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-4],
        [path.topAnchor constraintEqualToAnchor:cell.topAnchor constant:3],
        [size.leadingAnchor constraintEqualToAnchor:path.leadingAnchor],
        [size.topAnchor constraintEqualToAnchor:path.bottomAnchor constant:1],
        [note.leadingAnchor constraintEqualToAnchor:size.trailingAnchor constant:8],
        [note.firstBaselineAnchor constraintEqualToAnchor:size.firstBaselineAnchor],
        [note.trailingAnchor constraintLessThanOrEqualToAnchor:cell.trailingAnchor constant:-4],
    ]];
    return cell;
}

- (NSView *)headerCellInTable:(NSTableView *)table
{
    NSTableCellView *cell = [table makeViewWithIdentifier:kHeaderCell owner:self];
    if (cell)
        return cell;
    cell = [[NSTableCellView alloc] init];
    cell.identifier = kHeaderCell;
    NSTextField *title = TMTSectionHeading(NSLocalizedString(@"sweep.group.system", nil));
    title.translatesAutoresizingMaskIntoConstraints = NO;
    [cell addSubview:title];
    [NSLayoutConstraint activateConstraints:@[
        [title.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
        [title.trailingAnchor constraintLessThanOrEqualToAnchor:cell.trailingAnchor constant:-4],
        [title.bottomAnchor constraintEqualToAnchor:cell.bottomAnchor constant:-4],
    ]];
    return cell;
}

/// Title + note on the left, one ghost button on the right (admin launch rows, guides).
- (NSView *)actionCellInTable:(NSTableView *)table
{
    NSTableCellView *cell = [table makeViewWithIdentifier:kActionCell owner:self];
    if (cell)
        return cell;
    cell = [[NSTableCellView alloc] init];
    cell.identifier = kActionCell;
    NSTextField *title = [NSTextField labelWithString:@""];
    NSTextField *note = [NSTextField labelWithString:@""];
    NSButton *button = [TMTButton ghostButtonWithTitle:@"" target:self action:@selector(rowAction:)];
    title.tag = 4;
    note.tag = 2;
    button.tag = 5;
    title.lineBreakMode = NSLineBreakByTruncatingMiddle;
    note.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    for (NSView *v in @[ title, note, button ]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [cell addSubview:v];
    }
    [title setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [note setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [button setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [NSLayoutConstraint activateConstraints:@[
        // Same text inset as the checkbox rows.
        [title.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:24],
        [title.trailingAnchor constraintLessThanOrEqualToAnchor:button.leadingAnchor constant:-8],
        [title.topAnchor constraintEqualToAnchor:cell.topAnchor constant:3],
        [note.leadingAnchor constraintEqualToAnchor:title.leadingAnchor],
        [note.topAnchor constraintEqualToAnchor:title.bottomAnchor constant:1],
        [note.trailingAnchor constraintLessThanOrEqualToAnchor:button.leadingAnchor constant:-8],
        [button.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-4],
        [button.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
    ]];
    return cell;
}

- (NSView *)actionViewForItem:(SweepItem *)item inTable:(NSTableView *)table
{
    NSView *cell = [self actionCellInTable:table];
    NSTextField *title = [cell viewWithTag:4];
    NSTextField *note = [cell viewWithTag:2];
    NSButton *button = [cell viewWithTag:5];
    NSString *tip = nil;
    if (SweepIsSystem(item, SWEEP_SYS_LAUNCH_ADMIN)) {
        title.stringValue = item.url.path ?: @"";
        note.stringValue = NSLocalizedString(@"sweep.system.admin", nil);
        note.textColor = NSColor.systemOrangeColor;
        button.title = NSLocalizedString(@"sweep.reveal", nil);
        tip = [NSString stringWithFormat:@"%@\n%@", title.stringValue, NSLocalizedString(@"sweep.system.admin.hint", nil)];
    } else {
        NSString *key = item.guide == SweepGuideLoginItems ? @"sweep.guide.loginItems"
                      : item.guide == SweepGuideNotifications ? @"sweep.guide.notifications"
                      : item.guide == SweepGuideVPN ? @"sweep.guide.vpn"
                      : @"sweep.guide.menuBar";
        title.stringValue = NSLocalizedString(key, nil);
        note.stringValue = NSLocalizedString(@"sweep.guide.note", nil);
        note.textColor = TMTTheme.textSecondary;
        button.title = NSLocalizedString([key stringByAppendingString:@".open"], nil);
    }
    title.toolTip = tip;
    note.toolTip = tip;
    return cell;
}

- (void)rowAction:(NSButton *)sender
{
    NSInteger row = [_itemsTable rowForView:sender];
    if (row < 0 || (NSUInteger)row >= _items.count)
        return;
    SweepItem *item = _items[(NSUInteger)row];
    if (SweepIsSystem(item, SWEEP_SYS_LAUNCH_ADMIN) && item.url)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ item.url ]];
    else if (SweepIsSystem(item, SWEEP_SYS_GUIDE))
        SweepOpenGuide(item.guide, _selected.bundleID);
}

- (BOOL)tableView:(NSTableView *)tableView isGroupRow:(NSInteger)row
{
    if (tableView != _itemsTable || row < 0 || (NSUInteger)row >= _items.count)
        return NO;
    return _items[(NSUInteger)row].kind == SweepItemKindHeader;
}

- (CGFloat)tableView:(NSTableView *)tableView heightOfRow:(NSInteger)row
{
    if (tableView != _itemsTable)
        return tableView.rowHeight;
    BOOL header = row >= 0 && (NSUInteger)row < _items.count && _items[(NSUInteger)row].kind == SweepItemKindHeader;
    return header ? kHeaderRowHeight : kItemRowHeight;
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)tableColumn row:(NSInteger)row
{
    (void)tableColumn;
    if (tableView == _appsTable) {
        SweepApp *app = _filtered[(NSUInteger)row];
        NSTableCellView *cell = [self appCellInTable:tableView];
        cell.imageView.image = [NSWorkspace.sharedWorkspace iconForFile:app.url.path];
        cell.textField.stringValue = app.name;
        cell.textField.textColor = app.isProtected ? TMTTheme.textSecondary : TMTTheme.textPrimary;
        ((NSTextField *)[cell viewWithTag:1]).stringValue = SweepSizeText(app.size);
        return cell;
    }

    SweepItem *item = _items[(NSUInteger)row];
    if (item.kind == SweepItemKindHeader)
        return [self headerCellInTable:tableView];
    if (SweepHasAction(item))
        return [self actionViewForItem:item inTable:tableView];

    NSView *cell = [self itemCellInTable:tableView];
    NSButton *box = [cell viewWithTag:1];
    NSTextField *note = [cell viewWithTag:2];
    NSTextField *size = [cell viewWithTag:3];
    NSTextField *pathLabel = [cell viewWithTag:4];
    BOOL privacy = SweepIsSystem(item, SWEEP_SYS_PRIVACY);
    BOOL keychain = SweepIsSystem(item, SWEEP_SYS_KEYCHAIN);
    BOOL launch = SweepIsSystem(item, SWEEP_SYS_LAUNCH_USER);
    if (privacy)
        pathLabel.stringValue = NSLocalizedString(@"sweep.system.privacy", nil);
    else if (keychain)
        pathLabel.stringValue = [NSString stringWithFormat:NSLocalizedString(@"sweep.system.keychain", nil), item.service ?: @""];
    else
        pathLabel.stringValue = SweepItemTitle(item);
    pathLabel.textColor = item.isSelectable ? TMTTheme.textPrimary : TMTTheme.textSecondary;
    box.state = item.checked ? NSControlStateValueOn : NSControlStateValueOff;
    box.enabled = item.isSelectable && !_busy;
    note.textColor = NSColor.systemOrangeColor;
    NSString *hint = nil;
    if (item.needsPermission) {
        note.stringValue = NSLocalizedString(@"sweep.permission", nil);
    } else if (item.sharedWith) {
        note.stringValue = [NSString stringWithFormat:NSLocalizedString(@"sweep.match.shared", nil), item.sharedWith];
        hint = NSLocalizedString(@"sweep.match.shared.hint", nil);
    } else if (item.match == SWEEP_MATCH_PREFIX) {
        note.stringValue = NSLocalizedString(@"sweep.match.prefix", nil);
        hint = NSLocalizedString(@"sweep.match.hint", nil);
    } else if (item.match == SWEEP_MATCH_NAME) {
        note.stringValue = NSLocalizedString(@"sweep.match.name", nil);
        hint = NSLocalizedString(@"sweep.match.hint", nil);
    } else if (privacy || launch || keychain) {
        note.stringValue = privacy ? NSLocalizedString(@"sweep.system.privacy.note", nil)
                         : launch  ? NSLocalizedString(@"sweep.system.launch", nil)
                                   : (item.account ?: @"");
        note.textColor = TMTTheme.textSecondary;
    } else {
        note.stringValue = @"";
    }

    NSString *tip;
    if (privacy) {
        tip = [NSString stringWithFormat:NSLocalizedString(@"sweep.system.privacy.hint", nil), _selected.name ?: @""];
    } else if (keychain) {
        tip = NSLocalizedString(@"sweep.system.keychain.hint", nil);
    } else {
        NSMutableArray<NSString *> *lines = [NSMutableArray arrayWithObject:item.url.path.stringByAbbreviatingWithTildeInPath ?: @""];
        if (launch) {
            [lines addObject:NSLocalizedString(@"sweep.system.launch", nil)];
            if (item.jobLabel)
                [lines addObject:item.jobLabel];
        }
        if (hint)
            [lines addObject:hint];
        tip = [lines componentsJoinedByString:@"\n"];
    }
    box.toolTip = tip;
    note.toolTip = tip;
    pathLabel.toolTip = tip;
    size.stringValue = (item.needsPermission || privacy || keychain) ? @"" : SweepSizeText(item.size);
    return cell;
}

- (nullable NSTableRowView *)tableView:(NSTableView *)tableView rowViewForRow:(NSInteger)row
{
    (void)row;
    return tableView == _appsTable ? [[TMTSelectionRowView alloc] init] : nil;
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification
{
    if (notification.object != _appsTable)
        return;
    NSInteger row = _appsTable.selectedRow;
    SweepApp *app = (row >= 0 && (NSUInteger)row < _filtered.count) ? _filtered[(NSUInteger)row] : nil;
    if (app != _selected)
        [self selectApp:app];
}

- (void)toggleItem:(NSButton *)sender
{
    NSInteger row = [_itemsTable rowForView:sender];
    if (row < 0 || (NSUInteger)row >= _items.count)
        return;
    SweepItem *item = _items[(NSUInteger)row];
    if (_busy) {
        sender.state = item.checked ? NSControlStateValueOn : NSControlStateValueOff;
        return;
    }
    item.checked = item.isSelectable && sender.state == NSControlStateValueOn;
    [self updateFooter];
}

/// Double-click or context menu: show the item in Finder (full name, contents).
- (void)revealItem:(id)sender
{
    (void)sender;
    NSInteger row = _itemsTable.clickedRow;
    if (row < 0 || (NSUInteger)row >= _items.count)
        return;
    NSURL *url = _items[(NSUInteger)row].url;
    if (url)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ url ]];
}

/// Every Select-all row checked → uncheck every row; otherwise check the
/// Select-all rows (never keychain items, which stay as they are). Decided
/// from the model, not the checkbox, which cycles through the mixed state.
- (void)toggleAll:(id)sender
{
    (void)sender;
    if (_busy) {
        [self updateFooter];
        return;
    }
    BOOL allChecked = YES;
    for (SweepItem *item in _items) {
        if (item.inSelectAll && !item.checked)
            allChecked = NO;
    }
    for (SweepItem *item in _items) {
        if (allChecked)
            item.checked = NO;
        else if (item.inSelectAll)
            item.checked = YES;
    }
    [_itemsTable reloadData];
    [self updateFooter];
}

#pragma mark - Drag & drop

- (nullable NSURL *)droppedAppURL:(id<NSDraggingInfo>)info
{
    NSArray<NSURL *> *urls = [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                                                    options:@{ NSPasteboardURLReadingFileURLsOnlyKey: @YES }];
    NSURL *url = urls.firstObject;
    return [url.pathExtension isEqualToString:@"app"] ? url : nil;
}

- (NSDragOperation)tableView:(NSTableView *)tableView
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)dropOperation
{
    (void)row;
    (void)dropOperation;
    if (tableView != _appsTable || _busy || ![self droppedAppURL:info])
        return NSDragOperationNone;
    [tableView setDropRow:-1 dropOperation:NSTableViewDropOn];
    return NSDragOperationGeneric;
}

- (BOOL)tableView:(NSTableView *)tableView
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)dropOperation
{
    (void)row;
    (void)dropOperation;
    NSURL *url = tableView == _appsTable && !_busy ? [self droppedAppURL:info] : nil;
    if (!url)
        return NO;
    dispatch_async(_queue, ^{
        SweepApp *dropped = SweepAppAtURL(url);
        // A dropped app counts as installed for ownership too (its groups and embedded ids).
        NSDictionary<NSString *, SweepSignature *> *signature = dropped ? SweepBuildOwnershipIndex(@[ dropped.url ]) : nil;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (dropped)
                [self showDroppedApp:dropped ownership:signature];
        });
    });
    return YES;
}

- (void)showDroppedApp:(SweepApp *)dropped ownership:(nullable NSDictionary<NSString *, SweepSignature *> *)ownership
{
    SweepApp *known = nil;
    for (SweepApp *app in _apps) {
        if ([app.url.path isEqualToString:dropped.url.path])
            known = app;
    }
    if (!known) {
        known = dropped;
        _apps = [_apps arrayByAddingObject:dropped];
        if (ownership.count > 0) {
            NSMutableDictionary<NSString *, SweepSignature *> *merged = [_ownership mutableCopy];
            [merged addEntriesFromDictionary:ownership];
            _ownership = merged;
        }
        [self measureApps:@[ dropped ] generation:_listGeneration];
    }
    _search.stringValue = @"";
    _selected = nil;
    [self applyFilter];
    NSUInteger row = [_filtered indexOfObjectIdenticalTo:known];
    if (row != NSNotFound) {
        [_appsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
        [_appsTable scrollRowToVisible:(NSInteger)row];
    }
}

/// Whether leftovers include ~/Library/Containers and Group Containers. Looking there may
/// make macOS ask about other apps' data, so the first scan explains that and asks once.
- (BOOL)containersAllowed
{
    if ([NSUserDefaults.standardUserDefaults objectForKey:kContainers])
        return [NSUserDefaults.standardUserDefaults boolForKey:kContainers];
    _askingContainers = YES;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"alert.sweep.containers.title", nil);
    alert.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.sweep.containers.message", nil),
                                                       TMTAppDisplayName()];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.sweep.containers.scan", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.sweep.containers.skip", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    BOOL allowed = [alert runModal] == NSAlertFirstButtonReturn;
    _askingContainers = NO;
    [NSUserDefaults.standardUserDefaults setBool:allowed forKey:kContainers];
    return allowed;
}

#pragma mark - Actions

- (void)openFullDiskAccess:(id)sender
{
    (void)sender;
    TMTPrivacyOpenPane(TMTPrivacyPaneAllFiles);
}

- (NSArray<SweepItem *> *)checkedItems
{
    return [_items filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(SweepItem *item, NSDictionary *bindings) {
        (void)bindings;
        return item.checked && item.isSelectable;
    }]];
}

- (void)moveToTrash:(id)sender
{
    (void)sender;
    SweepApp *app = _selected;
    NSArray<SweepItem *> *checked = [self checkedItems];
    if (!app || app.isProtected || checked.count == 0 || _busy)
        return;

    // Recoverable (Trash) and permanent (privacy reset, keychain delete) in separate sections.
    NSMutableArray<NSString *> *trashLines = [NSMutableArray array];
    NSMutableArray<NSString *> *permanentLines = [NSMutableArray array];
    for (SweepItem *item in checked) {
        if (SweepGoesToTrash(item))
            [trashLines addObject:[NSString stringWithFormat:@"%@ (%@)", item.url.path.stringByAbbreviatingWithTildeInPath,
                                                         SweepSizeText(item.size)]];
        else if (SweepIsSystem(item, SWEEP_SYS_PRIVACY))
            [permanentLines addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.confirm.privacy", nil), app.name]];
        else if (SweepIsSystem(item, SWEEP_SYS_KEYCHAIN))
            [permanentLines addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.system.keychain", nil),
                                                                 item.service ?: @""]];
    }
    NSMutableArray<NSString *> *sections = [NSMutableArray array];
    if (trashLines.count > 0)
        [sections addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.confirm.message", nil), SweepBullets(trashLines)]];
    if (permanentLines.count > 0)
        [sections addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.confirm.permanent", nil),
                                                       SweepBullets(permanentLines)]];
    NSMutableArray<NSURL *> *admin = [NSMutableArray array];
    BOOL vpn = NO;
    for (SweepItem *item in _items) {
        if (SweepIsSystem(item, SWEEP_SYS_LAUNCH_ADMIN) && item.url)
            [admin addObject:item.url];
        vpn |= SweepIsSystem(item, SWEEP_SYS_GUIDE) && item.guide == SweepGuideVPN;
    }
    // Sandbox data of another app needs Full Disk Access: say so before anything is removed.
    NSMutableArray<SweepItem *> *fullDisk = [NSMutableArray array];
    for (SweepItem *item in checked) {
        if (SweepGoesToTrash(item) && !item.isAppBundle && SweepNeedsFullDisk(item.url))
            [fullDisk addObject:item];
    }
    BOOL warnFullDisk = fullDisk.count > 0 && !SweepHasFullDiskAccess();
    if (warnFullDisk) {
        NSMutableArray<NSString *> *lines = [NSMutableArray array];
        for (SweepItem *item in fullDisk)
            [lines addObject:SweepItemTitle(item)];
        [sections addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.confirm.fullDisk", nil), TMTAppDisplayName(),
                                                       SweepBullets(lines)]];
    }

    NSAlert *confirm = [[NSAlert alloc] init];
    confirm.alertStyle = NSAlertStyleCritical;
    confirm.messageText = [NSString stringWithFormat:NSLocalizedString(@"sweep.confirm.title", nil), app.name];
    confirm.informativeText = [sections componentsJoinedByString:@"\n\n"];
    [confirm addButtonWithTitle:NSLocalizedString(warnFullDisk ? @"sweep.confirm.rest" : @"sweep.trash", nil)].hasDestructiveAction = YES;
    if (warnFullDisk)
        [confirm addButtonWithTitle:NSLocalizedString(@"sweep.permission.open", nil)];
    [confirm addButtonWithTitle:NSLocalizedString(@"alert.cancel", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    NSModalResponse answer = [confirm runModal];
    if (warnFullDisk && answer == NSAlertSecondButtonReturn) {
        TMTPrivacyOpenPane(TMTPrivacyPaneAllFiles);
        return;
    }
    if (answer != NSAlertFirstButtonReturn)
        return;

    SweepRemoval *removal = [[SweepRemoval alloc] init];
    removal.admin = admin;
    removal.vpn = vpn;
    if (warnFullDisk) {
        for (SweepItem *item in fullDisk)
            [removal.kept addObject:SweepItemTitle(item)];
        NSMutableArray<SweepItem *> *rest = [checked mutableCopy];
        [rest removeObjectsInArray:fullDisk];
        checked = rest;
    }

    NSArray<NSRunningApplication *> *running =
        app.bundleID.length ? [NSRunningApplication runningApplicationsWithBundleIdentifier:app.bundleID] : @[];
    if (running.count == 0) {
        [self trashItems:checked removal:removal ofApp:app];
        return;
    }
    NSAlert *ask = [[NSAlert alloc] init];
    ask.messageText = [NSString stringWithFormat:NSLocalizedString(@"sweep.running.title", nil), app.name];
    ask.informativeText = NSLocalizedString(@"sweep.running.message", nil);
    [ask addButtonWithTitle:NSLocalizedString(@"sweep.running.quit", nil)];
    [ask addButtonWithTitle:NSLocalizedString(@"alert.cancel", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    if ([ask runModal] != NSAlertFirstButtonReturn)
        return;
    for (NSRunningApplication *instance in running)
        [instance terminate]; // never forceTerminate
    [self waitForQuit:running thenTrash:checked removal:removal ofApp:app];
}

- (void)waitForQuit:(NSArray<NSRunningApplication *> *)running
          thenTrash:(NSArray<SweepItem *> *)items
            removal:(SweepRemoval *)removal
              ofApp:(SweepApp *)app
{
    [_quitTimer invalidate];
    _quitTicks = 0;
    __weak SweepController *weakSelf = self;
    _quitTimer = [NSTimer scheduledTimerWithTimeInterval:kQuitPollInterval repeats:YES block:^(NSTimer *timer) {
        SweepController *strongSelf = weakSelf;
        if (!strongSelf) {
            [timer invalidate];
            return;
        }
        BOOL allGone = YES;
        for (NSRunningApplication *instance in running)
            allGone &= instance.isTerminated;
        if (allGone) {
            [timer invalidate];
            [strongSelf trashItems:items removal:removal ofApp:app];
        } else if (++strongSelf->_quitTicks >= kQuitPollTicks) {
            [timer invalidate];
            NSAlert *failed = [[NSAlert alloc] init];
            failed.messageText = [NSString stringWithFormat:NSLocalizedString(@"sweep.running.failed", nil), app.name];
            [failed addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
            SweepRunAlert(failed);
        }
    }];
}

/// The .app goes first and alone: if it cannot be moved to the Trash nothing else is touched.
/// A bundle we cannot rename (App Store, root-owned) goes through Finder, which asks for a password.
- (void)trashItems:(NSArray<SweepItem *> *)items removal:(SweepRemoval *)removal ofApp:(SweepApp *)app
{
    [self setBusy:YES];
    _status.stringValue = NSLocalizedString(@"sweep.working", nil);

    SweepItem *bundleRow = nil;
    for (SweepItem *item in items) {
        if (item.isAppBundle)
            bundleRow = item;
    }
    if (!bundleRow) {
        [self removeRest:items removal:removal ofApp:app];
        return;
    }
    removal.bundleAttempted = YES;
    if (!SweepItemStillRemovable(bundleRow)) {
        [removal.skipped addObject:app.url.path.stringByAbbreviatingWithTildeInPath];
        [self showResultForApp:app removal:removal];
        return;
    }
    if (SweepBundleNeedsFinder(app.url)) {
        [self finderTrash:items removal:removal ofApp:app];
        return;
    }
    [NSWorkspace.sharedWorkspace recycleURLs:@[ app.url ]
                           completionHandler:^(NSDictionary<NSURL *, NSURL *> *newURLs, NSError *error) {
                               (void)newURLs;
                               dispatch_async(dispatch_get_main_queue(), ^{
                                   if (!error) {
                                       removal.recycled = YES;
                                       [self removeRest:items removal:removal ofApp:app];
                                       return;
                                   }
                                   SweepLogFailure("recycle app", app.url, error);
                                   if (SweepErrorIsPermission(error)) {
                                       [self finderTrash:items removal:removal ofApp:app];
                                   } else {
                                       removal.bundleCause = @"sweep.result.bundle.failed";
                                       [self showResultForApp:app removal:removal];
                                   }
                               });
                           }];
}

- (void)finderTrash:(NSArray<SweepItem *> *)items removal:(SweepRemoval *)removal ofApp:(SweepApp *)app
{
    NSURL *url = app.url;
    dispatch_async(_queue, ^{
        OSStatus code = noErr;
        SweepFinderResult result = SweepFinderTrash(url, &code);
        if (result != SweepFinderTrashed)
            SweepLogFailure("finder delete", url, [NSError errorWithDomain:NSOSStatusErrorDomain code:code userInfo:nil]);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (result == SweepFinderTrashed) {
                removal.recycled = YES;
                [self removeRest:items removal:removal ofApp:app];
                return;
            }
            removal.automationDenied = result == SweepFinderDenied;
            removal.bundleCause = result == SweepFinderCancelled ? @"sweep.result.bundle.cancelled"
                                : result == SweepFinderDenied    ? @"sweep.result.bundle.denied"
                                                                 : @"sweep.result.bundle.failed";
            [self showResultForApp:app removal:removal];
        });
    });
}

/// Moves one leftover to the Trash; a failure keeps its cause.
static void SweepTrashLeftover(SweepItem *item, SweepRemoval *removal, const char *step)
{
    NSError *error = nil;
    NSString *shown = item.url.path.stringByAbbreviatingWithTildeInPath ?: @"";
    if ([NSFileManager.defaultManager trashItemAtURL:item.url resultingItemURL:nil error:&error]) {
        removal.removedAny = YES;
        return;
    }
    SweepLogFailure(step, item.url, error);
    if (SweepErrorIsPermission(error) && SweepNeedsFullDisk(item.url))
        [removal.failedFullDisk addObject:shown];
    else if (SweepErrorIsPermission(error))
        [removal.failedAdmin addObject:shown];
    else
        [removal.failed addObject:shown];
}

/// Off the main thread, after the .app: privacy reset → stop + trash user launch plists →
/// leftovers → keychain; then the result on main.
- (void)removeRest:(NSArray<SweepItem *> *)items removal:(SweepRemoval *)removal ofApp:(SweepApp *)app
{
    NSString *bundleID = app.bundleID;
    NSString *selfID = NSBundle.mainBundle.bundleIdentifier;
    NSArray<NSString *> *others = SweepOtherIDs(_apps, bundleID);
    dispatch_async(_queue, ^{
        for (SweepItem *item in items) {
            if (!SweepIsSystem(item, SWEEP_SYS_PRIVACY))
                continue;
            removal.privacyFailed = !SweepResetPrivacy(bundleID, selfID);
            if (removal.privacyFailed)
                SweepLogFailure("privacy reset", nil, nil);
            else
                removal.removedAny = YES;
        }
        for (SweepItem *item in items) {
            if (!SweepIsSystem(item, SWEEP_SYS_LAUNCH_USER))
                continue;
            if (!SweepItemStillRemovable(item)) {
                [removal.skipped addObject:item.url.path.stringByAbbreviatingWithTildeInPath ?: @""];
                continue;
            }
            // A plist whose Label is not the app's is never stopped: report its file name,
            // never the foreign label.
            if (SweepStopUserJob(item, bundleID, selfID, others) == SweepJobStopFailed)
                [removal.running addObject:item.jobLabel ?: item.url.lastPathComponent];
            SweepTrashLeftover(item, removal, "trash launch agent");
        }
        for (SweepItem *item in items) {
            if (item.kind != SweepItemKindFile)
                continue;
            if (!SweepItemStillRemovable(item))
                [removal.skipped addObject:item.url.path.stringByAbbreviatingWithTildeInPath ?: @""];
            else
                SweepTrashLeftover(item, removal, "trash leftover");
        }
        for (SweepItem *item in items) {
            if (!SweepIsSystem(item, SWEEP_SYS_KEYCHAIN))
                continue;
            if (SweepDeleteKeychainItem(item, bundleID, selfID, others)) {
                removal.removedAny = YES;
            } else {
                SweepLogFailure("keychain delete", nil, nil);
                [removal.keychain addObject:item.service ?: @""];
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [self showResultForApp:app removal:removal];
        });
    });
}

/// While a removal runs, nothing that changes the selection can be used: the app list,
/// search, checkboxes, Select all and Trash.
- (void)setBusy:(BOOL)busy
{
    _busy = busy;
    _appsTable.enabled = !busy;
    _search.enabled = !busy;
    _selectAll.enabled = !busy;
    [_itemsTable reloadData]; // checkbox enabled state
    [self updateFooter];
}

- (void)showResultForApp:(SweepApp *)app removal:(SweepRemoval *)removal
{
    [self setBusy:NO];
    NSMutableArray<NSString *> *parts = [NSMutableArray array];
    if (removal.bundleCause)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(removal.bundleCause, nil), app.name]];
    if (removal.kept.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.kept", nil), SweepBullets(removal.kept)]];
    if (removal.skipped.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.skipped", nil), SweepBullets(removal.skipped)]];
    if (removal.failedFullDisk.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.failed.fullDisk", nil),
                                                    SweepBullets(removal.failedFullDisk)]];
    if (removal.failedAdmin.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.failed.admin", nil),
                                                    SweepBullets(removal.failedAdmin)]];
    if (removal.failed.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.failed", nil), SweepBullets(removal.failed)]];
    if (removal.privacyFailed)
        [parts addObject:NSLocalizedString(@"sweep.result.privacy", nil)];
    if (removal.running.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.running", nil), SweepBullets(removal.running)]];
    if (removal.keychain.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.keychain", nil), SweepBullets(removal.keychain)]];
    NSMutableArray<NSString *> *adminPaths = [NSMutableArray array];
    for (NSURL *url in removal.admin)
        [adminPaths addObject:url.path];
    if (adminPaths.count > 0)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.admin", nil), SweepBullets(adminPaths)]];
    BOOL vpn = removal.recycled && removal.vpn;
    if (removal.recycled)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.guide", nil), app.name]];
    if (vpn)
        [parts addObject:[NSString stringWithFormat:NSLocalizedString(@"sweep.result.vpn", nil), app.name]];

    // "moved to the Trash" only when the .app really is in the Trash.
    NSString *title = removal.recycled ? @"sweep.result.title"
                    : (removal.bundleAttempted || !removal.removedAny) ? @"sweep.result.title.none"
                                                                         : @"sweep.result.title.partial";
    NSAlert *result = [[NSAlert alloc] init];
    result.messageText = [NSString stringWithFormat:NSLocalizedString(title, nil), app.name];
    result.informativeText = [parts componentsJoinedByString:@"\n\n"];
    [result addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
    NSModalResponse loginItems = NSModalResponseAbort, reveal = NSModalResponseAbort, vpnPane = NSModalResponseAbort;
    NSModalResponse fullDisk = NSModalResponseAbort, automation = NSModalResponseAbort;
    NSModalResponse next = NSAlertSecondButtonReturn;
    if (removal.recycled) {
        [result addButtonWithTitle:NSLocalizedString(@"sweep.guide.loginItems.open", nil)];
        loginItems = next++;
    }
    if (vpn) {
        [result addButtonWithTitle:NSLocalizedString(@"sweep.guide.vpn.open", nil)];
        vpnPane = next++;
    }
    if (removal.failedFullDisk.count > 0) {
        [result addButtonWithTitle:NSLocalizedString(@"sweep.permission.open", nil)];
        fullDisk = next++;
    }
    if (removal.automationDenied) {
        [result addButtonWithTitle:NSLocalizedString(@"sweep.automation.open", nil)];
        automation = next++;
    }
    if (removal.admin.count > 0) {
        [result addButtonWithTitle:NSLocalizedString(@"sweep.reveal", nil)];
        reveal = next++;
    }
    NSModalResponse response = SweepRunAlert(result);
    if (response == loginItems)
        SweepOpenGuide(SweepGuideLoginItems, app.bundleID);
    else if (response == vpnPane)
        SweepOpenGuide(SweepGuideVPN, app.bundleID);
    else if (response == fullDisk)
        TMTPrivacyOpenPane(TMTPrivacyPaneAllFiles);
    else if (response == automation)
        TMTPrivacyOpenPane(TMTPrivacyPaneAutomation);
    else if (response == reveal)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:removal.admin];

    [_appsTable deselectAll:nil];
    [self selectApp:nil];
    [self refreshSection];
}

@end
