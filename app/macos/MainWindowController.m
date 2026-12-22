// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "MainWindowController.h"

#import "AppSettings.h"
#import "HubRemote.h"
#import "LaunchAtLogin.h"
#import "TMTCircuitBackgroundView.h"
#import "TMTLanguage.h"
#import "TMTTheme.h"
#import "tmt_product.h"

#include "tmt_version.h"
#if TMT_IS_HUB
#import "HubReset.h"
#import "TMTReset.h"
#endif

#if TMT_IS_HUB
// Compact: the app list scrolls, so the Hub never needs a tall or wide window.
static const CGFloat kWindowWidth = 800.0;
static const CGFloat kWindowHeight = 520.0;
// New name so a frame saved at the old, larger size is not restored.
static NSString *const kFrameName = @"TMTHubWindow";
#else
static const CGFloat kWindowWidth = 900.0;
static const CGFloat kWindowHeight = 500.0;
static NSString *const kFrameName = @"TMTMainWindow";
#endif
static const CGFloat kSidebarWidth = 160.0;
static const CGFloat kContentInset = 28.0;
static NSString *const kCellIdentifier = @"section";

/// Content area: top-down layout.
@interface TMTFlippedView : NSView
@end

@implementation TMTFlippedView
- (BOOL)isFlipped
{
    return YES;
}
@end

/// Module apps: General and About behind the gear in the title bar, one tab each.
@interface TMTSettingsPopoverController : NSViewController
- (instancetype)initWithSections:(NSArray<id<TMTSettingsSection>> *)sections;
- (void)selectSection:(id<TMTSettingsSection>)section;
@end

@implementation MainWindowController {
    NSArray<id<TMTSettingsSection>> *_sections;          // sidebar rows (Hub) or the app's pages
    NSArray<id<TMTSettingsSection>> *_settingsSections;  // module apps: General + About (gear)
    NSTableView *_sidebar;                               // Hub only
    NSSegmentedControl *_pageTabs;                       // module apps with more than one page
    NSButton *_gearButton;
    NSPopover *_settingsPopover;
    TMTSettingsPopoverController *_settingsController;
    TMTFlippedView *_content;
    NSView *_currentView;
    NSInteger _currentIndex;
    NSArray<NSLayoutConstraint *> *_currentConstraints;
    BOOL _hasSavedFrame;   // position/size remembered from an earlier session
}

- (instancetype)initWithSections:(NSArray<id<TMTSettingsSection>> *)sections
{
    NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, kWindowWidth, kWindowHeight)
                                                   styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                             NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                     backing:NSBackingStoreBuffered
                                                       defer:YES];
    if (!(self = [super initWithWindow:window]))
        return nil;
    _currentIndex = -1;
    window.title = [NSString stringWithFormat:NSLocalizedString(@"window.title", nil), TMTAppDisplayName()];
    window.releasedWhenClosed = NO;
    window.delegate = self;
    [TMTTheme applyToWindow:window];
#if TMT_IS_HUB
    _sections = [sections copy];
    window.contentMinSize = NSMakeSize(760, 420);
    [self buildSidebarWindow:window];
#else
    NSMutableArray *pages = [NSMutableArray array], *settings = [NSMutableArray array];
    for (id<TMTSettingsSection> section in sections) {
        BOOL isSetting = [(NSObject *)section isKindOfClass:TMTGeneralSection.class]
                      || [(NSObject *)section isKindOfClass:TMTAboutSection.class];
        [isSetting ? settings : pages addObject:section];
    }
    _sections = [pages copy];
    _settingsSections = [settings copy];
    window.contentMinSize = NSMakeSize(640, 360);
    [self buildModuleWindow:window];
#endif
    // Reopens where the user left it (each app keeps its own frame in its defaults).
    _hasSavedFrame = [window setFrameUsingName:kFrameName];
    window.frameAutosaveName = kFrameName;
    if (_sections.count > 0)
        [self selectSectionAtIndex:0];
    return self;
}

/// Hosts view over the circuit background as the window's content.
- (void)installContent:(NSView *)view inWindow:(NSWindow *)window
{
    // The circuit sits behind the whole window.
    TMTCircuitBackgroundView *background = [[TMTCircuitBackgroundView alloc] initWithProductId:@(TMT_PRODUCT_ID)];
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [background addSubview:view];
    [NSLayoutConstraint activateConstraints:@[
        [view.topAnchor constraintEqualToAnchor:background.topAnchor],
        [view.bottomAnchor constraintEqualToAnchor:background.bottomAnchor],
        [view.leadingAnchor constraintEqualToAnchor:background.leadingAnchor],
        [view.trailingAnchor constraintEqualToAnchor:background.trailingAnchor],
    ]];
    NSViewController *root = [[NSViewController alloc] init];
    root.view = background;
    window.contentViewController = root;
    [window setContentSize:NSMakeSize(kWindowWidth, kWindowHeight)];
}

/// Module app: the module fills the window; General/About sit behind a gear in the title bar.
/// A tool window, so it may go full screen.
- (void)buildModuleWindow:(NSWindow *)window
{
    _content = [[TMTFlippedView alloc] init];
    [self installContent:_content inWindow:window];
    window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;

    NSMutableArray<NSView *> *items = [NSMutableArray array];
    if (_sections.count > 1) {
        NSMutableArray<NSString *> *titles = [NSMutableArray array];
        for (id<TMTSettingsSection> section in _sections)
            [titles addObject:section.sectionTitle];
        _pageTabs = [NSSegmentedControl segmentedControlWithLabels:titles trackingMode:NSSegmentSwitchTrackingSelectOne
                                                            target:self action:@selector(selectPage:)];
        _pageTabs.controlSize = NSControlSizeSmall;
        [items addObject:_pageTabs];
    }
    _gearButton = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"gearshape"
                                                     accessibilityDescription:NSLocalizedString(@"window.settings", nil)]
                                     target:self action:@selector(toggleSettings:)];
    _gearButton.bordered = NO;
    _gearButton.contentTintColor = TMTTheme.accent;
    _gearButton.toolTip = NSLocalizedString(@"window.settings", nil);
    [items addObject:_gearButton];
    NSStackView *bar = [NSStackView stackViewWithViews:items];
    bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    bar.spacing = 12;
    bar.edgeInsets = NSEdgeInsetsMake(0, 0, 0, 12);
    NSSize size = bar.fittingSize;
    bar.frame = NSMakeRect(0, 0, size.width, MAX(size.height, 28));
    NSTitlebarAccessoryViewController *accessory = [[NSTitlebarAccessoryViewController alloc] init];
    accessory.view = bar;
    accessory.layoutAttribute = NSLayoutAttributeTrailing;
    [window addTitlebarAccessoryViewController:accessory];

    _settingsController = [[TMTSettingsPopoverController alloc] initWithSections:_settingsSections];
    _settingsPopover = [[NSPopover alloc] init];
    _settingsPopover.behavior = NSPopoverBehaviorTransient;
    _settingsPopover.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    _settingsPopover.contentViewController = _settingsController;
}

- (void)selectPage:(NSSegmentedControl *)sender
{
    [self showSectionAtIndex:sender.selectedSegment];
}

- (void)toggleSettings:(id)sender
{
    (void)sender;
    if (_settingsPopover.shown)
        [_settingsPopover performClose:nil];
    else
        [_settingsPopover showRelativeToRect:_gearButton.bounds ofView:_gearButton preferredEdge:NSRectEdgeMaxY];
}

- (void)selectSectionAtIndex:(NSInteger)index
{
    if (_sidebar)
        [_sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)index] byExtendingSelection:NO];
    else
        [self showSectionAtIndex:index];
}

/// Hub: sidebar of sections next to the content.
- (void)buildSidebarWindow:(NSWindow *)window
{
    // Sidebar: plain table on a translucent navy panel; the circuit shows through.
    _sidebar = [[NSTableView alloc] init];
    _sidebar.style = NSTableViewStylePlain;
    _sidebar.headerView = nil;
    _sidebar.rowHeight = 30;
    _sidebar.intercellSpacing = NSMakeSize(0, 2);
    _sidebar.backgroundColor = NSColor.clearColor;
    _sidebar.allowsEmptySelection = NO;
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"title"];
    column.resizingMask = NSTableColumnAutoresizingMask;
    [_sidebar addTableColumn:column];
    _sidebar.dataSource = self;
    _sidebar.delegate = self;
    NSScrollView *sidebarScroll = [[NSScrollView alloc] init];
    sidebarScroll.documentView = _sidebar;
    sidebarScroll.hasVerticalScroller = YES;
    sidebarScroll.autohidesScrollers = YES;
    sidebarScroll.drawsBackground = NO;
    sidebarScroll.automaticallyAdjustsContentInsets = YES;   // below the traffic lights
    NSView *sidebarPanel = [[NSView alloc] init];
    sidebarPanel.wantsLayer = YES;
    sidebarPanel.layer.backgroundColor = TMTTheme.sidebar.CGColor;
    sidebarScroll.translatesAutoresizingMaskIntoConstraints = NO;
    [sidebarPanel addSubview:sidebarScroll];
    [NSLayoutConstraint activateConstraints:@[
        [sidebarScroll.topAnchor constraintEqualToAnchor:sidebarPanel.topAnchor],
        [sidebarScroll.bottomAnchor constraintEqualToAnchor:sidebarPanel.bottomAnchor],
        [sidebarScroll.leadingAnchor constraintEqualToAnchor:sidebarPanel.leadingAnchor],
        [sidebarScroll.trailingAnchor constraintEqualToAnchor:sidebarPanel.trailingAnchor],
    ]];
    NSViewController *sidebarController = [[NSViewController alloc] init];
    sidebarController.view = sidebarPanel;

    // Content: pages are short, so no scrolling; the window never gets smaller than the page.
    _content = [[TMTFlippedView alloc] init];
    NSViewController *contentController = [[NSViewController alloc] init];
    contentController.view = _content;

    NSSplitViewItem *sidebarItem = [NSSplitViewItem splitViewItemWithViewController:sidebarController];
    sidebarItem.minimumThickness = kSidebarWidth;
    sidebarItem.maximumThickness = kSidebarWidth;   // fixed: the content takes any extra width
    sidebarItem.canCollapse = NO;
    NSSplitViewItem *contentItem = [NSSplitViewItem splitViewItemWithViewController:contentController];
    NSSplitViewController *split = [[NSSplitViewController alloc] init];
    split.splitViewItems = @[ sidebarItem, contentItem ];
    split.splitView.dividerStyle = NSSplitViewDividerStyleThin;

    [self installContent:split.view inWindow:window];
    [window.contentViewController addChildViewController:split];
    // A settings window: no full screen, and the green button does nothing.
    window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenNone;
    [window standardWindowButton:NSWindowZoomButton].enabled = NO;
    [_sidebar reloadData];
}

- (void)showWindowAndActivate
{
    if (_currentIndex >= 0 && (NSUInteger)_currentIndex < _sections.count)
        [_sections[(NSUInteger)_currentIndex] refreshSection];
    // While the window is open the app is a regular app: Dock icon and its own menu.
    NSApp.mainMenu = [self buildMainMenu];
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    [NSApp activateIgnoringOtherApps:YES];
    if (!self.window.visible && !(_hasSavedFrame && [self isOnSomeScreen]))
        [self centerOnActiveScreen];
    _hasSavedFrame = YES;   // from now on the autosaved frame is the user's
    [self.window makeKeyAndOrderFront:nil];
}

/// NO when the remembered frame is on a screen that is gone (unplugged display).
- (BOOL)isOnSomeScreen
{
    for (NSScreen *screen in NSScreen.screens)
        if (NSIntersectsRect(screen.visibleFrame, self.window.frame))
            return YES;
    return NO;
}

/// First open: the middle of the screen the pointer is on (NSWindow -center sits a third from the top).
- (void)centerOnActiveScreen
{
    NSPoint mouse = NSEvent.mouseLocation;
    NSScreen *screen = NSScreen.mainScreen;
    for (NSScreen *s in NSScreen.screens)
        if (NSPointInRect(mouse, s.frame))
            screen = s;
    NSRect visible = screen.visibleFrame, frame = self.window.frame;
    frame.origin.x = round(NSMidX(visible) - frame.size.width / 2);
    frame.origin.y = round(NSMidY(visible) - frame.size.height / 2);
    [self.window setFrame:frame display:NO];
}

#pragma mark - Main menu (only while the window is open)

- (NSMenu *)buildMainMenu
{
    NSString *name = TMTAppDisplayName();
    NSMenu *main = [[NSMenu alloc] init];

    NSMenu *app = [[NSMenu alloc] initWithTitle:name];
    [app addItemWithTitle:[NSString stringWithFormat:NSLocalizedString(@"menu.about", nil), name]
                   action:@selector(showAbout:) keyEquivalent:@""].target = self;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:[NSString stringWithFormat:NSLocalizedString(@"menu.quit", nil), name]
                   action:@selector(quitFromMenu:) keyEquivalent:@"q"].target = self;
    [main addItemWithTitle:name action:nil keyEquivalent:@""].submenu = app;

    // Standard first-responder actions, so ⌘C/⌘V work in text fields.
    NSMenu *edit = [[NSMenu alloc] initWithTitle:NSLocalizedString(@"menu.edit", nil)];
    [edit addItemWithTitle:NSLocalizedString(@"menu.undo", nil) action:NSSelectorFromString(@"undo:") keyEquivalent:@"z"];
    [edit addItemWithTitle:NSLocalizedString(@"menu.redo", nil) action:NSSelectorFromString(@"redo:") keyEquivalent:@"Z"];
    [edit addItem:NSMenuItem.separatorItem];
    [edit addItemWithTitle:NSLocalizedString(@"menu.cut", nil) action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:NSLocalizedString(@"menu.copy", nil) action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:NSLocalizedString(@"menu.paste", nil) action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:NSLocalizedString(@"menu.selectAll", nil) action:@selector(selectAll:) keyEquivalent:@"a"];
    [main addItemWithTitle:edit.title action:nil keyEquivalent:@""].submenu = edit;

    NSMenu *windowMenu = [[NSMenu alloc] initWithTitle:NSLocalizedString(@"menu.window", nil)];
    [windowMenu addItemWithTitle:NSLocalizedString(@"menu.close", nil)
                          action:@selector(closeFromMenu:) keyEquivalent:@"w"].target = self;
    [main addItemWithTitle:windowMenu.title action:nil keyEquivalent:@""].submenu = windowMenu;
    return main;
}

/// Quit / Close answer only for this window, never for a panel (Clip picker, Snap overlay…).
- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    if (item.action == @selector(quitFromMenu:) || item.action == @selector(closeFromMenu:))
        return self.window.isKeyWindow;
    return YES;
}

- (void)quitFromMenu:(id)sender
{
    (void)sender;
    [NSApp terminate:nil];
}

- (void)closeFromMenu:(id)sender
{
    (void)sender;
    [self.window performClose:nil];
}

- (void)showAbout:(id)sender
{
    (void)sender;
    for (id<TMTSettingsSection> section in [_sections arrayByAddingObjectsFromArray:_settingsSections ?: @[]])
        if ([(NSObject *)section isKindOfClass:[TMTAboutSection class]])
            [self showSection:section];
}

- (void)showSection:(id<TMTSettingsSection>)section
{
    NSUInteger index = [_sections indexOfObjectIdenticalTo:section];
    if (index != NSNotFound) {
        [self selectSectionAtIndex:(NSInteger)index];
        [self showWindowAndActivate];
        return;
    }
    if ([_settingsSections indexOfObjectIdenticalTo:section] == NSNotFound)
        return;
    [self showWindowAndActivate];
    [_settingsController selectSection:section];
    if (!_settingsPopover.shown)
        [self toggleSettings:nil];
}

- (void)showSectionAtIndex:(NSInteger)index
{
    if (index < 0 || (NSUInteger)index >= _sections.count)
        return;
    _currentIndex = index;
    _pageTabs.selectedSegment = index;
    id<TMTSettingsSection> section = _sections[(NSUInteger)index];
    NSView *view = section.sectionView;
    [section refreshSection];
    if (view == _currentView)
        return;
    [NSLayoutConstraint deactivateConstraints:_currentConstraints ?: @[]];
    [_currentView removeFromSuperview];
    _currentView = view;
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [_content addSubview:view];
    // Top-aligned below the title bar at its natural height; natural width unless the section
    // fills the width. The page sets the window's minimum height, so nothing is ever clipped.
    NSLayoutGuide *safe = _content.safeAreaLayoutGuide;
    BOOL fills = [section respondsToSelector:@selector(sectionFillsWidth)] && section.sectionFillsWidth;
    NSLayoutConstraint *trailing =
        fills ? [view.trailingAnchor constraintEqualToAnchor:_content.trailingAnchor constant:-kContentInset]
              : [view.trailingAnchor constraintLessThanOrEqualToAnchor:_content.trailingAnchor constant:-kContentInset];
    BOOL fillsHeight = [section respondsToSelector:@selector(sectionFillsHeight)] && section.sectionFillsHeight;
    NSLayoutConstraint *bottom =
        fillsHeight ? [safe.bottomAnchor constraintEqualToAnchor:view.bottomAnchor constant:kContentInset]
                    : [safe.bottomAnchor constraintGreaterThanOrEqualToAnchor:view.bottomAnchor constant:kContentInset];
    // Safe area only for the top (title bar): its leading inset also covers the sidebar.
    _currentConstraints = @[
        [view.topAnchor constraintEqualToAnchor:safe.topAnchor constant:6],
        [view.leadingAnchor constraintEqualToAnchor:_content.leadingAnchor constant:kContentInset],
        trailing,
        bottom,
    ];
    [NSLayoutConstraint activateConstraints:_currentConstraints];
}

#pragma mark - NSWindowDelegate

- (void)windowWillClose:(NSNotification *)notification
{
    // Back to menu bar only: no Dock icon, no menu that could answer ⌘Q/⌘W for a panel.
    (void)notification;
    NSApp.mainMenu = nil;
    NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
}

#pragma mark - Sidebar

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView
{
    (void)tableView;
    return (NSInteger)_sections.count;
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)tableColumn row:(NSInteger)row
{
    (void)tableColumn;
    NSTableCellView *cell = [tableView makeViewWithIdentifier:kCellIdentifier owner:self];
    if (!cell) {
        cell = [[NSTableCellView alloc] init];
        cell.identifier = kCellIdentifier;
        NSImageView *image = [[NSImageView alloc] init];
        NSTextField *text = [NSTextField labelWithString:@""];
        image.translatesAutoresizingMaskIntoConstraints = NO;
        text.translatesAutoresizingMaskIntoConstraints = NO;
        text.lineBreakMode = NSLineBreakByTruncatingTail;
        image.contentTintColor = TMTTheme.accent;
        text.textColor = TMTTheme.textPrimary;
        [cell addSubview:image];
        [cell addSubview:text];
        cell.imageView = image;
        cell.textField = text;
        [NSLayoutConstraint activateConstraints:@[
            [image.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:16],
            [image.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [image.widthAnchor constraintEqualToConstant:18],
            [image.heightAnchor constraintEqualToConstant:18],
            [text.leadingAnchor constraintEqualToAnchor:image.trailingAnchor constant:6],
            [text.trailingAnchor constraintLessThanOrEqualToAnchor:cell.trailingAnchor constant:-4],
            [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        ]];
    }
    id<TMTSettingsSection> section = _sections[(NSUInteger)row];
    cell.imageView.image = section.sectionIcon;
    cell.textField.stringValue = section.sectionTitle;
    return cell;
}

- (NSTableRowView *)tableView:(NSTableView *)tableView rowViewForRow:(NSInteger)row
{
    (void)tableView;
    (void)row;
    return [[TMTSelectionRowView alloc] init];
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification
{
    (void)notification;
    [self showSectionAtIndex:_sidebar.selectedRow];
}

@end

#pragma mark - General

/// One setting line inside a card: symbol, title + hint, control on the trailing edge.
/// hintLabel (optional) receives the hint, for a line that shows progress there.
static NSView *TMTSettingLineWithHint(NSString *symbol, NSString *title, NSString *hint, NSView *control,
                                      NSTextField *__strong *hintLabel)
{
    NSImageView *icon = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil]];
    icon.contentTintColor = TMTTheme.accent;
    icon.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:16 weight:NSFontWeightMedium];
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    [icon.widthAnchor constraintEqualToConstant:24].active = YES;
    NSTextField *name = [NSTextField labelWithString:title];
    name.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    name.textColor = TMTTheme.textPrimary;
    NSTextField *detail = [NSTextField wrappingLabelWithString:hint];
    detail.font = [NSFont systemFontOfSize:11];
    detail.textColor = TMTTheme.textSecondary;
    NSStackView *text = [NSStackView stackViewWithViews:@[ name, detail ]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 2;
    [text setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [control setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *line = [NSStackView stackViewWithViews:@[ icon, text ]];
    [line addView:control inGravity:NSStackViewGravityTrailing];   // flush with the card's edge
    line.alignment = NSLayoutAttributeCenterY;
    line.spacing = 12;
    if (hintLabel)
        *hintLabel = detail;
    return line;
}

static NSView *TMTSettingLine(NSString *symbol, NSString *title, NSString *hint, NSView *control)
{
    return TMTSettingLineWithHint(symbol, title, hint, control, NULL);
}

/// Card holding lines separated by hairlines.
static TMTCardView *TMTSettingsCard(NSArray<NSView *> *lines)
{
    TMTCardView *card = [[TMTCardView alloc] init];
    NSStackView *stack = [[NSStackView alloc] init];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeWidth;
    stack.spacing = 12;
    for (NSUInteger i = 0; i < lines.count; i++) {
        if (i > 0) {
            NSBox *rule = [[NSBox alloc] init];
            rule.boxType = NSBoxCustom;
            rule.borderColor = [TMTTheme.cardBorder colorWithAlphaComponent:0.6];
            rule.borderWidth = 1;
            rule.translatesAutoresizingMaskIntoConstraints = NO;
            [rule.heightAnchor constraintEqualToConstant:1].active = YES;
            TMTStackAddFullWidth(stack, rule);
        }
        TMTStackAddFullWidth(stack, lines[i]);
    }
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [card addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:card.topAnchor constant:14],
        [stack.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-14],
        [stack.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:16],
        [stack.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-16],
    ]];
    return card;
}

@implementation TMTGeneralSection {
    NSStackView *_view;
    NSSwitch *_launchSwitch;
    NSPopUpButton *_languagePopUp;
    TMTButton *_quitButton;
#if TMT_IS_HUB
    TMTButton *_resetButton;
    NSTextField *_resetHint;   // shows the progress while a reset runs
#endif
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.general", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"gearshape" accessibilityDescription:nil];
}

- (NSView *)sectionView
{
    if (_view)
        return _view;
    _view = TMTSectionStack();
    _view.alignment = NSLayoutAttributeWidth;
    _launchSwitch = [[NSSwitch alloc] init];
    _launchSwitch.target = self;
    _launchSwitch.action = @selector(toggleLaunchAtLogin:);
    NSString *quitTitle = [NSString stringWithFormat:NSLocalizedString(@"menu.quit", nil), TMTAppDisplayName()];
    TMTButton *quit = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"general.quit.button", nil)
                                               target:self action:@selector(quit:)];
    _quitButton = quit;
    _languagePopUp = [TMTLanguage popUpWithTarget:self action:@selector(languageChanged:)];
    NSMutableArray<NSView *> *lines = [NSMutableArray array];
#if TMT_IS_HUB
    NSString *languageHint = NSLocalizedString(@"general.language.hint.hub", nil);
#else
    NSString *languageHint = NSLocalizedString(@"general.language.hint", nil);
#endif
    [lines addObject:TMTSettingLine(@"globe", NSLocalizedString(@"general.language.title", nil), languageHint, _languagePopUp)];
    [lines addObject:TMTSettingLine(@"power", NSLocalizedString(@"menu.launchAtLogin", nil),
                                    NSLocalizedString(@"general.launch.hint", nil), _launchSwitch)];
    [lines addObject:TMTSettingLine(@"xmark.circle", quitTitle, NSLocalizedString(@"general.quit.hint", nil), quit)];
    NSMutableArray<TMTButton *> *buttons = [NSMutableArray arrayWithObject:quit];
#if TMT_IS_HUB
    _resetButton = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"general.reset.button", nil)
                                            target:self action:@selector(resetToDefaults:)];
    [lines addObject:TMTSettingLineWithHint(@"arrow.counterclockwise", NSLocalizedString(@"general.reset.title", nil),
                                            NSLocalizedString(@"general.reset.hint", nil), _resetButton, &_resetHint)];
    [buttons addObject:_resetButton];
#endif
    TMTStackAddFullWidth(_view, TMTSettingsCard(lines));
    // Same width as the switch above, so the controls line up.
    // NSSwitch draws its track outside its alignment rect; match the drawn track.
    NSEdgeInsets track = _launchSwitch.alignmentRectInsets;
    for (TMTButton *button in buttons) {
        [button setContentHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
        [button.leadingAnchor constraintEqualToAnchor:_launchSwitch.leadingAnchor constant:-track.left].active = YES;
        [button.trailingAnchor constraintEqualToAnchor:_launchSwitch.trailingAnchor constant:track.right].active = YES;
    }
    [self refreshSection];
    return _view;
}

- (void)refreshSection
{
    _launchSwitch.state = LaunchAtLogin.isEnabled ? NSControlStateValueOn : NSControlStateValueOff;
    [_languagePopUp selectItemWithTag:TMTLanguage.current];
}

- (void)languageChanged:(NSPopUpButton *)sender
{
    HubLanguage language = (HubLanguage)sender.selectedTag;
#if TMT_IS_HUB
    // Always pushed, so picking the Hub's own language again brings apps that drifted back.
    if (![TMTLanguage applyToChannelApps:language])
        return;
    TMTHubRemote *remote = self.remote;
    [TMTLanguage askRelaunchThen:^(BOOL now) {
        [TMTLanguage postLanguage:language relaunch:now];
        if (!now)
            return;
        // Hear which apps were busy before this Hub restarts, or their replies are lost.
        void (^restart)(NSArray<NSString *> *) = ^(NSArray<NSString *> *deferred) {
            if (deferred.count)
                [TMTLanguage showDeferred:deferred];
            if (![TMTLanguage relaunch])
                [TMTLanguage showBusy];
        };
        if (remote)
            [remote collectDeferredLanguageFor:1.0 then:restart];
        else
            restart(@[]);
    }];
#else
    if (![TMTLanguage apply:language])
        return;
    [TMTLanguage askRelaunchThen:^(BOOL now) {
        if (now && ![TMTLanguage relaunch])
            [TMTLanguage showBusy];
    }];
#endif
}

- (void)toggleLaunchAtLogin:(id)sender
{
    (void)sender;
    NSError *error = nil;
    if (![LaunchAtLogin setEnabled:!LaunchAtLogin.isEnabled error:&error]) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = NSLocalizedString(@"alert.launchAtLogin.title", nil);
        alert.informativeText = error.localizedDescription ?: @"";
        [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
        [NSApp activateIgnoringOtherApps:YES];
        [alert runModal];
    }
    [self refreshSection];
}

- (void)quit:(id)sender
{
    (void)sender;
    [NSApp terminate:nil];
}

#if TMT_IS_HUB
/// Reset to Defaults: every TMT app of this channel back to first-install settings and privacy
/// permissions (user data stays), then this Hub resets itself and starts again.
- (void)resetToDefaults:(id)sender
{
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleCritical;
    alert.messageText = NSLocalizedString(@"alert.reset.title", nil);
    alert.informativeText = NSLocalizedString(@"alert.reset.message", nil);
    NSButton *confirm = [alert addButtonWithTitle:NSLocalizedString(@"alert.reset.confirm", nil)];
    NSButton *cancel = [alert addButtonWithTitle:NSLocalizedString(@"alert.cancel", nil)];
    confirm.keyEquivalent = @"";   // Return cancels: a reset is never one keypress away
    cancel.keyEquivalent = @"\r";
    [NSApp activateIgnoringOtherApps:YES];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return;
    [self setResetting:YES];
    [TMTHubReset resetChannelAppsThen:^(NSArray<NSString *> *failed) {
        if (failed.count) {
            NSAlert *report = [[NSAlert alloc] init];
            report.messageText = NSLocalizedString(@"alert.reset.failed.title", nil);
            report.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.reset.failed.message", nil),
                                                                [failed componentsJoinedByString:@", "]];
            [report addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
            [NSApp activateIgnoringOtherApps:YES];
            [report runModal];
        }
        // The Hub last: its own settings, Launch at Login and permissions, then a fresh start.
        NSString *own = NSBundle.mainBundle.bundleIdentifier;
        if (own) {
            TMTResetClearDefaults(own);
            [NSUserDefaults.standardUserDefaults synchronize];
        }
        TMTResetForgetLoginItem();
        if (own)
            [TMTHubReset resetPrivacyOf:own];
        if (![TMTLanguage relaunch]) {
            [TMTLanguage showBusy];
            [self setResetting:NO];
        }
    }];
}

- (void)setResetting:(BOOL)resetting
{
    _resetButton.enabled = !resetting;
    _quitButton.enabled = !resetting;
    _languagePopUp.enabled = !resetting;
    _launchSwitch.enabled = !resetting;
    // The button keeps its short title (it is only as wide as the switch above); the hint,
    // which wraps, says what is going on.
    _resetHint.stringValue = NSLocalizedString(resetting ? @"general.reset.working" : @"general.reset.hint", nil);
}
#endif

@end

#pragma mark - About

@implementation TMTAboutSection {
    NSStackView *_view;
}

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.about", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"info.circle" accessibilityDescription:nil];
}

- (NSView *)sectionView
{
    if (_view)
        return _view;
    // Centred: glowing icon, name, version pill, tagline.
    _view = TMTSectionStack();
    _view.alignment = NSLayoutAttributeCenterX;
    _view.spacing = 10;
    _view.edgeInsets = NSEdgeInsetsMake(36, 0, 0, 0);
    NSImageView *icon = [NSImageView imageViewWithImage:NSApp.applicationIconImage];
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    [icon.widthAnchor constraintEqualToConstant:112].active = YES;
    [icon.heightAnchor constraintEqualToConstant:112].active = YES;
    icon.wantsLayer = YES;
    icon.layer.masksToBounds = NO;
    icon.layer.shadowColor = TMTTheme.accent.CGColor;
    icon.layer.shadowRadius = 22;
    icon.layer.shadowOffset = CGSizeZero;
    icon.layer.shadowOpacity = 0.55f;
    NSTextField *name = [NSTextField labelWithString:TMTAppDisplayName()];
    name.font = [NSFont systemFontOfSize:24 weight:NSFontWeightBold];
    name.textColor = TMTTheme.textPrimary;
    NSTextField *version = [NSTextField labelWithString:
        [NSString stringWithFormat:NSLocalizedString(@"window.about.version", nil), @TMT_APP_VERSION_DISPLAY]];
    version.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightMedium];
    version.textColor = TMTTheme.accent;
    version.selectable = YES;
    TMTCardView *pill = [[TMTCardView alloc] init];
    pill.borderColor = [TMTTheme.accent colorWithAlphaComponent:0.6];
    version.translatesAutoresizingMaskIntoConstraints = NO;
    [pill addSubview:version];
    [NSLayoutConstraint activateConstraints:@[
        [version.topAnchor constraintEqualToAnchor:pill.topAnchor constant:4],
        [version.bottomAnchor constraintEqualToAnchor:pill.bottomAnchor constant:-4],
        [version.leadingAnchor constraintEqualToAnchor:pill.leadingAnchor constant:12],
        [version.trailingAnchor constraintEqualToAnchor:pill.trailingAnchor constant:-12],
    ]];
    NSTextField *tagline = [NSTextField labelWithString:NSLocalizedString(@"about.tagline", nil)];
    tagline.font = [NSFont systemFontOfSize:12];
    tagline.textColor = TMTTheme.textSecondary;
    [_view addArrangedSubview:icon];
    [_view setCustomSpacing:18 afterView:icon];
    [_view addArrangedSubview:name];
    [_view addArrangedSubview:pill];
    [_view setCustomSpacing:16 afterView:pill];
    [_view addArrangedSubview:tagline];
    // "© 2026 Thu Tran (TMT Electronic)" from the bundle (cmake/version.cmake TMT_COPYRIGHT).
    NSString *copyright = NSBundle.mainBundle.infoDictionary[@"NSHumanReadableCopyright"];
    if (copyright.length) {
        NSTextField *owner = [NSTextField labelWithString:copyright];
        owner.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
        owner.textColor = [TMTTheme.textSecondary colorWithAlphaComponent:0.8];
        [_view setCustomSpacing:4 afterView:tagline];
        [_view addArrangedSubview:owner];
    }
    return _view;
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (void)refreshSection
{
}

@end

#pragma mark - Settings popover (module apps)

static const CGFloat kPopoverWidth = 440;

@implementation TMTSettingsPopoverController {
    NSArray<id<TMTSettingsSection>> *_sections;
    NSSegmentedControl *_tabs;
    NSView *_container;
    NSView *_shown;
}

- (instancetype)initWithSections:(NSArray<id<TMTSettingsSection>> *)sections
{
    if ((self = [super initWithNibName:nil bundle:nil]))
        _sections = [sections copy];
    return self;
}

- (void)loadView
{
    NSMutableArray<NSString *> *titles = [NSMutableArray array];
    for (id<TMTSettingsSection> section in _sections)
        [titles addObject:section.sectionTitle];
    _tabs = [NSSegmentedControl segmentedControlWithLabels:titles trackingMode:NSSegmentSwitchTrackingSelectOne
                                                    target:self action:@selector(selectTab:)];
    _container = [[NSView alloc] init];
    NSStackView *stack = TMTSectionStack();
    stack.alignment = NSLayoutAttributeCenterX;
    stack.spacing = 14;
    stack.edgeInsets = NSEdgeInsetsMake(16, 16, 16, 16);
    [stack addArrangedSubview:_tabs];
    TMTStackAddFullWidth(stack, _container);
    [stack.widthAnchor constraintEqualToConstant:kPopoverWidth].active = YES;
    self.view = stack;
    [self showTabAtIndex:0];
}

- (void)selectSection:(id<TMTSettingsSection>)section
{
    NSUInteger index = [_sections indexOfObjectIdenticalTo:section];
    if (index != NSNotFound)
        [self showTabAtIndex:(NSInteger)index];
}

- (void)selectTab:(NSSegmentedControl *)sender
{
    [self showTabAtIndex:sender.selectedSegment];
}

- (void)showTabAtIndex:(NSInteger)index
{
    (void)self.view;   // loads the tabs
    if (index < 0 || (NSUInteger)index >= _sections.count)
        return;
    _tabs.selectedSegment = index;
    id<TMTSettingsSection> section = _sections[(NSUInteger)index];
    NSView *view = section.sectionView;
    [section refreshSection];
    if (view == _shown)
        return;
    [_shown removeFromSuperview];
    _shown = view;
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [_container addSubview:view];
    [NSLayoutConstraint activateConstraints:@[
        [view.topAnchor constraintEqualToAnchor:_container.topAnchor],
        [view.bottomAnchor constraintEqualToAnchor:_container.bottomAnchor],
        [view.leadingAnchor constraintEqualToAnchor:_container.leadingAnchor],
        [view.trailingAnchor constraintEqualToAnchor:_container.trailingAnchor],
    ]];
}

@end
