// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HubAppsSection.h"

#import <QuartzCore/QuartzCore.h>

#import "AppSettings.h"
#import "HubRemote.h"
#import "TMTTheme.h"

#include "hub_catalog.h"
#include "hub_migrate.h"

static NSString *const kPermissionsNoteDone = @"hub.permissionsNoteDone";
static const CGFloat kCardSpacing = 10;
static const CGFloat kCardsMinHeight = 200;   // about two lines of cards before scrolling
static const CGFloat kScrollerGutter = 14;    // overlay scroller width plus a little air

/// Controls of one app card, updated in place on refresh.
@interface TMTHubRow : NSObject
@property (nonatomic) const HubApp *app;
@property (nonatomic, strong) TMTCardView *card;
@property (nonatomic, strong) NSImageView *icon;
@property (nonatomic, strong) TMTStatusLED *led;
@property (nonatomic, strong) NSTextField *status;
@property (nonatomic, strong) NSTextField *version;
@property (nonatomic, strong) NSButton *open;   // Open while running or for a tool, else Start
@property (nonatomic, strong) NSButton *quit;   // shown only while running
@property (nonatomic, strong) NSSwitch *iconSwitch;
@property (nonatomic, strong) NSView *iconRow;
@property (nonatomic, copy, nullable) NSURL *url;
@property (nonatomic, copy, nullable) NSString *bundleId;
@property (nonatomic) BOOL pending;            // Start/Quit sent, state not changed yet
@property (nonatomic) BOOL pendingWasRunning;  // running state when the button was clicked
@property (nonatomic) NSUInteger pendingGeneration;  // bumped per Start/Quit; stale timers ignore it
@end

@implementation TMTHubRow
@end

static NSTextField *TMTLabel(NSString *text, CGFloat size, NSFontWeight weight, NSColor *color)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = [NSFont systemFontOfSize:size weight:weight];
    label.textColor = color;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    [label setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                    forOrientation:NSLayoutConstraintOrientationHorizontal];
    return label;
}

@implementation HubAppsSection {
    NSStackView *_view;
    NSArray<TMTHubRow *> *_rows;
    NSView *_note;   // one-time permissions banner, nil once dismissed
    NSTextField *_summary;
    NSButton *_startAll;
    TMTHubRemote *_remote;
    BOOL _beta;
}

- (instancetype)initWithRemote:(TMTHubRemote *)remote
{
    if ((self = [super init])) {
        _remote = remote;
        __weak HubAppsSection *weakSelf = self;
        remote.onChange = ^{ [weakSelf remoteChanged]; };
        _beta = [NSBundle.mainBundle.bundleIdentifier hasSuffix:@".beta"];
        // Module apps are menu bar only (LSUIElement), which gets no launch/terminate workspace
        // notifications; the running list itself is observable for every app.
        [NSWorkspace.sharedWorkspace addObserver:self forKeyPath:@"runningApplications"
                                         options:0 context:NULL];
        // An app installed while the Hub is open launches nothing: look again whenever the
        // Hub's window comes to the front.
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(windowFocused:)
                                                   name:NSWindowDidBecomeKeyNotification object:nil];
    }
    return self;
}

- (void)dealloc
{
    [NSWorkspace.sharedWorkspace removeObserver:self forKeyPath:@"runningApplications"];
    [NSNotificationCenter.defaultCenter removeObserver:self];
}

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.apps", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"square.grid.2x2" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

/// The card list scrolls inside the window instead of growing it.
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
    if ([self needsPermissionsNote]) {
        _note = [self permissionsNote];
        TMTStackAddFullWidth(_view, _note);
    }

    // Two cards per line; the lines share the page width.
    NSMutableArray<TMTHubRow *> *rows = [NSMutableArray array];
    NSStackView *grid = [[NSStackView alloc] init];
    grid.orientation = NSUserInterfaceLayoutOrientationVertical;
    grid.alignment = NSLayoutAttributeWidth;
    grid.spacing = kCardSpacing;
    for (size_t i = 0; i < HUB_APP_COUNT; i += 2) {
        NSMutableArray<NSView *> *pair = [NSMutableArray array];
        for (size_t j = i; j < i + 2 && j < HUB_APP_COUNT; j++) {
            TMTHubRow *row = [self rowForApp:hub_app_at(j)];
            [rows addObject:row];
            [pair addObject:row.card];
        }
        // An odd last card keeps its column width: an empty cell takes the other half.
        if (pair.count == 1)
            [pair addObject:[[NSView alloc] init]];
        NSStackView *line = [NSStackView stackViewWithViews:pair];
        line.distribution = NSStackViewDistributionFillEqually;
        line.alignment = NSLayoutAttributeTop;
        line.spacing = kCardSpacing;
        TMTStackAddFullWidth(grid, line);
        // Equal columns whatever the text length (long status lines truncate instead).
        for (NSUInteger k = 1; k < pair.count; k++)
            [pair[k].widthAnchor constraintEqualToAnchor:pair[0].widthAnchor].active = YES;
    }
    _rows = [rows copy];
    // The cards scroll; the header and hint stay put, so the window can stay compact.
    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.borderType = NSNoBorder;
    scroll.drawsBackground = NO;
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    grid.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.documentView = grid;   // NSStackView is flipped: the cards start at the top
    NSClipView *clip = scroll.contentView;
    [NSLayoutConstraint activateConstraints:@[
        [grid.topAnchor constraintEqualToAnchor:clip.topAnchor],
        [grid.leadingAnchor constraintEqualToAnchor:clip.leadingAnchor],
        // A gutter on the right for the overlay scroller, so it never covers the cards.
        [grid.widthAnchor constraintEqualToAnchor:clip.widthAnchor constant:-kScrollerGutter],
        [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:kCardsMinHeight],
    ]];
    [scroll setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationVertical];
    TMTStackAddFullWidth(_view, scroll);

    NSTextField *hint = [NSTextField wrappingLabelWithString:NSLocalizedString(@"hub.hint", nil)];
    hint.textColor = TMTTheme.textSecondary;
    hint.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    TMTStackAddFullWidth(_view, hint);
    [self refreshSection];
    return _view;
}

/// Robot (the Hub's icon) with a slow breathing glow, name and the running count.
- (NSView *)header
{
    NSImageView *robot = [NSImageView imageViewWithImage:NSApp.applicationIconImage];
    robot.translatesAutoresizingMaskIntoConstraints = NO;
    [robot.widthAnchor constraintEqualToConstant:48].active = YES;
    [robot.heightAnchor constraintEqualToConstant:48].active = YES;
    robot.wantsLayer = YES;
    robot.layer.masksToBounds = NO;
    robot.layer.shadowColor = TMTTheme.accent.CGColor;
    robot.layer.shadowRadius = 12;
    robot.layer.shadowOffset = CGSizeZero;
    robot.layer.shadowOpacity = 0.5f;
    if (!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
        CABasicAnimation *breathe = [CABasicAnimation animationWithKeyPath:@"shadowOpacity"];
        breathe.fromValue = @0.25;
        breathe.toValue = @0.9;
        breathe.duration = 1.6;
        breathe.autoreverses = YES;
        breathe.repeatCount = HUGE_VALF;
        breathe.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
        [robot.layer addAnimation:breathe forKey:@"breathe"];
    }

    NSTextField *name = TMTLabel(TMTAppDisplayName(), 17, NSFontWeightSemibold, TMTTheme.textPrimary);
    _summary = TMTLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);
    NSStackView *text = [NSStackView stackViewWithViews:@[ name, _summary ]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 2;
    NSStackView *header = [NSStackView stackViewWithViews:@[ robot, text ]];
    _startAll = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"hub.startAll", nil)
                                           target:self action:@selector(startAll:)];
    [header addView:_startAll inGravity:NSStackViewGravityTrailing];
    header.alignment = NSLayoutAttributeCenterY;
    header.spacing = 14;
    return header;
}

/// The Hub runs in the old all-in-one's domain: module-owned keys there mean the user came
/// from it, and each module app needs its macOS permissions granted again. Shown until dismissed.
- (BOOL)needsPermissionsNote
{
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    if ([defaults boolForKey:kPermissionsNoteDone])
        return NO;
    NSDictionary<NSString *, id> *own = [defaults persistentDomainForName:NSBundle.mainBundle.bundleIdentifier];
    for (NSString *key in own)
        for (size_t i = 0; i < HUB_APP_COUNT; i++)
            if (hub_migrate_owns_key(hub_app_at(i)->id, key.UTF8String))
                return YES;
    return NO;
}

- (NSView *)permissionsNote
{
    TMTCardView *banner = [[TMTCardView alloc] init];
    banner.borderColor = TMTTheme.accent;
    NSImageView *info = [NSImageView imageViewWithImage:
        [NSImage imageWithSystemSymbolName:@"lock.shield" accessibilityDescription:nil]];
    info.contentTintColor = TMTTheme.accent;
    NSTextField *text = [NSTextField wrappingLabelWithString:NSLocalizedString(@"hub.permissions.note", nil)];
    text.textColor = TMTTheme.textPrimary;
    [text setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                   forOrientation:NSLayoutConstraintOrientationHorizontal];
    TMTButton *ok = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"hub.permissions.ok", nil)
                                             target:self
                                             action:@selector(dismissPermissionsNote:)];
    NSStackView *content = [NSStackView stackViewWithViews:@[ info, text, ok ]];
    content.alignment = NSLayoutAttributeCenterY;
    content.spacing = 12;
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [banner addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.topAnchor constraintEqualToAnchor:banner.topAnchor constant:12],
        [content.bottomAnchor constraintEqualToAnchor:banner.bottomAnchor constant:-12],
        [content.leadingAnchor constraintEqualToAnchor:banner.leadingAnchor constant:14],
        [content.trailingAnchor constraintEqualToAnchor:banner.trailingAnchor constant:-14],
    ]];
    return banner;
}

- (void)dismissPermissionsNote:(NSButton *)sender
{
    (void)sender;
    [NSUserDefaults.standardUserDefaults setBool:YES forKey:kPermissionsNoteDone];
    [_view removeArrangedSubview:_note];
    [_note removeFromSuperview];
    _note = nil;
}

- (TMTHubRow *)rowForApp:(const HubApp *)app
{
    TMTHubRow *row = [[TMTHubRow alloc] init];
    row.app = app;
    row.card = [[TMTCardView alloc] init];

    row.icon = [[NSImageView alloc] init];
    row.icon.translatesAutoresizingMaskIntoConstraints = NO;
    [row.icon.widthAnchor constraintEqualToConstant:36].active = YES;
    [row.icon.heightAnchor constraintEqualToConstant:36].active = YES;

    // The Beta Hub lists the Beta apps: show their real bundle names ("TMT Snap Beta").
    // "Beta" is part of the brand name, like the bundle names, so it is not translated.
    NSString *appName = _beta ? [NSString stringWithFormat:@"%s Beta", app->name] : @(app->name);
    NSTextField *name = TMTLabel(appName, 13, NSFontWeightBold, TMTTheme.textPrimary);
    NSString *key = [NSString stringWithFormat:@"hub.app.%s", app->id];
    NSTextField *detail = TMTLabel(NSLocalizedString(key, nil), 11, NSFontWeightRegular, TMTTheme.textSecondary);
    // A long description wraps to a second line instead of ending in "…".
    detail.lineBreakMode = NSLineBreakByWordWrapping;
    detail.usesSingleLineMode = NO;
    detail.maximumNumberOfLines = 2;
    detail.preferredMaxLayoutWidth = 0;   // follow the column width
    row.led = [[TMTStatusLED alloc] initWithFrame:NSZeroRect];
    row.status = TMTLabel(@"", 11, NSFontWeightRegular, TMTTheme.textSecondary);
    NSStackView *statusLine = [NSStackView stackViewWithViews:@[ row.led, row.status ]];
    statusLine.alignment = NSLayoutAttributeCenterY;
    statusLine.spacing = 5;
    NSStackView *text = [NSStackView stackViewWithViews:@[ name, detail, statusLine ]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 2;
    [text setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                   forOrientation:NSLayoutConstraintOrientationHorizontal];

    // Start while a background app is closed (a tool shows Open: launching opens its window);
    // Open + Quit while it runs (refreshSection switches them).
    row.open = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"hub.start", nil) target:self action:@selector(openOrStartApp:)];
    [row.open setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    row.quit = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"hub.quit", nil) target:self action:@selector(quitApp:)];
    [row.quit setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];

    // The app's own menu bar icon; the Hub remembers it while the app is closed.
    row.iconSwitch = [[NSSwitch alloc] init];
    row.iconSwitch.controlSize = NSControlSizeMini;
    row.iconSwitch.target = self;
    row.iconSwitch.action = @selector(iconSwitched:);
    NSTextField *iconLabel = TMTLabel(NSLocalizedString(@"hub.showIcon", nil), 11, NSFontWeightRegular, TMTTheme.textSecondary);
    NSStackView *iconRow = [NSStackView stackViewWithViews:@[ row.iconSwitch, iconLabel ]];
    iconRow.spacing = 6;
    row.iconRow = iconRow;

    // Open above Quit, in the trailing gravity: every card's buttons line up at the right edge.
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ row.open, row.quit ]];
    buttons.orientation = NSUserInterfaceLayoutOrientationVertical;
    buttons.spacing = 6;
    [row.open.widthAnchor constraintEqualToConstant:64].active = YES;
    [row.quit.widthAnchor constraintEqualToConstant:64].active = YES;
    // Plain constraints, not a stack: the buttons column stays pinned to the right edge
    // whatever the text width or how many buttons show.
    NSView *top = [[NSView alloc] init];
    for (NSView *view in @[ row.icon, text, buttons ]) {
        view.translatesAutoresizingMaskIntoConstraints = NO;
        [top addSubview:view];
    }
    [NSLayoutConstraint activateConstraints:@[
        [row.icon.leadingAnchor constraintEqualToAnchor:top.leadingAnchor],
        [row.icon.centerYAnchor constraintEqualToAnchor:top.centerYAnchor],
        [text.leadingAnchor constraintEqualToAnchor:row.icon.trailingAnchor constant:10],
        [text.topAnchor constraintGreaterThanOrEqualToAnchor:top.topAnchor],
        [text.centerYAnchor constraintEqualToAnchor:top.centerYAnchor],
        [text.trailingAnchor constraintLessThanOrEqualToAnchor:buttons.leadingAnchor constant:-10],
        [buttons.trailingAnchor constraintEqualToAnchor:top.trailingAnchor],
        [buttons.topAnchor constraintGreaterThanOrEqualToAnchor:top.topAnchor],
        [buttons.centerYAnchor constraintEqualToAnchor:top.centerYAnchor],
        [buttons.widthAnchor constraintEqualToConstant:64],
    ]];
    NSLayoutConstraint *fitText = [top.heightAnchor constraintEqualToAnchor:text.heightAnchor];
    NSLayoutConstraint *fitButtons = [top.heightAnchor constraintGreaterThanOrEqualToAnchor:buttons.heightAnchor];
    NSLayoutConstraint *fitIcon = [top.heightAnchor constraintGreaterThanOrEqualToAnchor:row.icon.heightAnchor];
    fitText.priority = NSLayoutPriorityDefaultHigh;   // grows past the text when the buttons are taller
    [NSLayoutConstraint activateConstraints:@[ fitText, fitButtons, fitIcon ]];
    // Bottom line: icon switch, and the version under the buttons (keeps the status line short).
    row.version = TMTLabel(@"", 11, NSFontWeightRegular, TMTTheme.textSecondary);
    NSStackView *bottom = [NSStackView stackViewWithViews:@[ iconRow ]];
    [bottom addView:row.version inGravity:NSStackViewGravityTrailing];
    bottom.alignment = NSLayoutAttributeCenterY;
    NSStackView *content = [NSStackView stackViewWithViews:@[ top, bottom ]];
    content.orientation = NSUserInterfaceLayoutOrientationVertical;
    content.alignment = NSLayoutAttributeLeading;
    content.spacing = 8;
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [row.card addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.topAnchor constraintEqualToAnchor:row.card.topAnchor constant:12],
        [content.bottomAnchor constraintEqualToAnchor:row.card.bottomAnchor constant:-12],
        [content.leadingAnchor constraintEqualToAnchor:row.card.leadingAnchor constant:12],
        [content.trailingAnchor constraintEqualToAnchor:row.card.trailingAnchor constant:-12],
        [top.widthAnchor constraintEqualToAnchor:content.widthAnchor],
        [bottom.widthAnchor constraintEqualToAnchor:content.widthAnchor],
    ]];
    return row;
}

/// This channel's app only: a prod Hub never finds or opens a Beta app, and a Beta Hub never a
/// prod one. Launch Services may not know a bundle outside the Applications folders (e.g. a fresh
/// build), so a running copy counts too.
- (void)resolveRow:(TMTHubRow *)row
{
    row.url = nil;
    row.bundleId = nil;
    char buf[64];
    if (hub_bundle_id(row.app, _beta ? 1 : 0, buf, sizeof buf) != 0)
        return;
    NSString *bid = @(buf);
    NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:bid];
    if (!url)
        url = [NSRunningApplication runningApplicationsWithBundleIdentifier:bid].firstObject.bundleURL;
    if (url) {
        row.url = url;
        row.bundleId = bid;
    }
}

- (void)refreshSection
{
    long running = 0, closed = 0;   // closed: background apps only (what Start All starts)
    for (TMTHubRow *row in _rows) {
        [self resolveRow:row];
        // The switch always shows what the Hub knows (announced, pending or remembered).
        row.iconSwitch.state = [_remote wantsIconForApp:@(row.app->id)] ? NSControlStateValueOn
                                                                      : NSControlStateValueOff;
        if (!row.url) {
            row.card.alphaValue = 0.55;
            row.icon.image = [NSImage imageWithSystemSymbolName:@"app.dashed" accessibilityDescription:nil];
            row.icon.contentTintColor = TMTTheme.textSecondary;
            row.led.on = NO;
            row.status.stringValue = NSLocalizedString(@"hub.status.missing", nil);
            row.version.stringValue = @"";
            row.open.hidden = YES;
            row.quit.hidden = YES;
            row.iconRow.hidden = YES;
            continue;
        }
        row.card.alphaValue = 1;
        row.icon.image = [NSWorkspace.sharedWorkspace iconForFile:row.url.path];
        BOOL isRunning = [self isRunning:row.app];
        running += isRunning;
        closed += !isRunning && row.app->background;
        row.led.on = isRunning;
        row.status.stringValue = NSLocalizedString(isRunning ? @"hub.status.running" : @"hub.status.stopped", nil);
        NSString *version = [NSBundle bundleWithURL:row.url].infoDictionary[@"CFBundleShortVersionString"];
        row.version.stringValue = version.length
            ? [NSString stringWithFormat:NSLocalizedString(@"hub.version", nil), version] : @"";
        if (row.pending && isRunning != row.pendingWasRunning)
            row.pending = NO;
        row.open.title = NSLocalizedString(isRunning || !row.app->background ? @"hub.open" : @"hub.start", nil);
        row.open.enabled = !row.pending;
        row.open.hidden = NO;
        row.quit.enabled = !row.pending;
        row.quit.hidden = !isRunning;
        row.iconRow.hidden = NO;
    }
    _summary.stringValue = [NSString stringWithFormat:NSLocalizedString(@"hub.header.running", nil),
                                                      running, (long)HUB_APP_COUNT];
    _startAll.hidden = closed == 0;
}

/// Starts every installed background app that is stopped (tools are left for the user to open).
- (void)startAll:(NSButton *)sender
{
    (void)sender;
    for (TMTHubRow *row in _rows)
        if (row.url && row.app->background && !row.pending && ![self isRunning:row.app])
            [self openOrStartApp:row.open];
}

/// Only this channel's copy counts: a running Beta app never lights a prod Hub's LED.
- (BOOL)isRunning:(const HubApp *)app
{
    char buf[64];
    if (hub_bundle_id(app, _beta ? 1 : 0, buf, sizeof buf) != 0)
        return NO;
    return [self liveInstancesOf:@(buf)].count > 0;
}

/// The terminate notification arrives while the quitting app is still listed; skip it.
- (NSArray<NSRunningApplication *> *)liveInstancesOf:(NSString *)bundleId
{
    NSPredicate *live = [NSPredicate predicateWithBlock:^BOOL(NSRunningApplication *app, NSDictionary *bindings) {
        (void)bindings;
        return !app.terminated;
    }];
    return [[NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId]
        filteredArrayUsingPredicate:live];
}

/// Fires on any app launch/quit on the Mac (KVO may arrive off the main thread).
- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id> *)change context:(void *)context
{
    (void)keyPath; (void)object; (void)change; (void)context;
    __weak HubAppsSection *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf remoteChanged]; });
}

- (void)windowFocused:(NSNotification *)notification
{
    if (_view.window && notification.object == _view.window)
        [self refreshSection];
}

- (void)remoteChanged
{
    if (_view)
        [self refreshSection];
}

- (void)iconSwitched:(NSSwitch *)sender
{
    for (TMTHubRow *row in _rows) {
        if (row.iconSwitch == sender) {
            BOOL wants = sender.state == NSControlStateValueOn;
            [_remote setWantsIcon:wants forApp:@(row.app->id)];
            // Enabling menu bar icon also starts the app if it is currently closed.
            if (wants && row.url && !row.pending && ![self isRunning:row.app])
                [self openOrStartApp:row.open];
            break;
        }
    }
}

/// Start/Quit keep the card's buttons disabled until the running list shows the change, or for a
/// few seconds if the app refuses or fails. Returns the block that ends the wait early.
- (void (^)(void))beginPending:(TMTHubRow *)row wasRunning:(BOOL)wasRunning
{
    row.pending = YES;
    row.pendingWasRunning = wasRunning;
    row.pendingGeneration++;
    row.open.enabled = NO;
    row.quit.enabled = NO;
    __weak HubAppsSection *weakSelf = self;
    __weak TMTHubRow *weakRow = row;
    NSUInteger generation = row.pendingGeneration;
    void (^settle)(void) = ^{
        // A later Start/Quit owns the wait now: an older timer must not end it early.
        if (weakRow.pendingGeneration != generation)
            return;
        weakRow.pending = NO;
        [weakSelf remoteChanged];
    };
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), settle);
    return settle;
}

/// A closed app is started. A running one is opened again: its reopen handler shows its window
/// (and brings back a hidden menu bar icon), so there is nothing to wait for.
- (void)openOrStartApp:(NSButton *)sender
{
    for (TMTHubRow *row in _rows) {
        if (row.open != sender || !row.url)
            continue;
        BOOL running = [self liveInstancesOf:row.bundleId].count > 0;
        void (^settle)(void) = running ? nil : [self beginPending:row wasRunning:NO];
        [NSWorkspace.sharedWorkspace openApplicationAtURL:row.url
                                            configuration:[NSWorkspaceOpenConfiguration configuration]
                                        completionHandler:^(NSRunningApplication *app, NSError *error) {
            (void)app;
            if (error && settle)
                dispatch_async(dispatch_get_main_queue(), settle);
        }];
        return;
    }
}

/// A running app is asked to quit normally (it may save state first).
- (void)quitApp:(NSButton *)sender
{
    for (TMTHubRow *row in _rows) {
        if (row.quit != sender || !row.url)
            continue;
        NSArray<NSRunningApplication *> *running = [self liveInstancesOf:row.bundleId];
        if (running.count == 0)
            return;
        [self beginPending:row wasRunning:YES];
        for (NSRunningApplication *app in running)
            [app terminate];
        return;
    }
}

@end
