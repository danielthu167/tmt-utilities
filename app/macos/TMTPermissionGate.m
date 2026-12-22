// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTPermissionGate.h"

#import "AppSettings.h"

@implementation TMTPermissionRequirement

+ (instancetype)requirementWithTitle:(NSString *)title pane:(TMTPrivacyPane)pane check:(BOOL (^)(void))check
{
    TMTPermissionRequirement *requirement = [[self alloc] init];
    requirement->_title = [title copy];
    requirement->_pane = pane;
    requirement->_check = [check copy];
    return requirement;
}

@end

@interface TMTPermissionGate () <NSWindowDelegate>
@property (nonatomic, readonly) BOOL allGranted;
@end

@implementation TMTPermissionGate {
    NSArray<TMTPermissionRequirement *> *_requirements;
    void (^_onReady)(void);
    void (^_onLost)(void);
    NSTimer *_timer;
    NSWindow *_window;
    NSArray<NSTextField *> *_statusLabels;
    NSArray<NSButton *> *_openButtons;
    NSMutableArray<NSNumber *> *_granted;   // last state per row: the UI changes only on change
    BOOL _ready;                            // onReady ran and nothing was lost since
}

- (instancetype)initWithRequirements:(NSArray<TMTPermissionRequirement *> *)requirements
                             onReady:(void (^)(void))onReady
                              onLost:(void (^)(void))onLost
{
    if ((self = [super init])) {
        _requirements = [requirements copy];
        _onReady = [onReady copy];
        _onLost = [onLost copy];
        _granted = [NSMutableArray arrayWithCapacity:requirements.count];
        for (NSUInteger i = 0; i < requirements.count; i++)
            [_granted addObject:@NO];
    }
    return self;
}

- (void)start
{
    __weak TMTPermissionGate *weakSelf = self;
    if (!_timer)
        _timer = [NSTimer scheduledTimerWithTimeInterval:1.0 repeats:YES
                                                   block:^(NSTimer *t) { (void)t; [weakSelf recheck]; }];
    [self recheck];
}

- (void)stop
{
    [_timer invalidate];
    _timer = nil;
    _ready = NO;
    [_window orderOut:nil];
}

- (BOOL)allGranted
{
    for (NSNumber *granted in _granted)
        if (!granted.boolValue)
            return NO;
    return YES;
}

- (void)recheck
{
    if (!_timer)
        return;
    for (NSUInteger i = 0; i < _requirements.count; i++) {
        BOOL granted = _requirements[i].check();
        if (granted != _granted[i].boolValue) {
            _granted[i] = @(granted);
            [self updateRow:i];
        }
    }
    if (self.allGranted) {
        [_window orderOut:nil];
        if (!_ready) {
            _ready = YES;
            if (_onReady)
                _onReady();
        }
        return;
    }
    if (_ready) {
        _ready = NO;
        if (_onLost)
            _onLost();
    }
    [self showWindow];
}

#pragma mark - Window

- (void)showWindow
{
    if (!_window)
        [self buildWindow];
    if (_window.visible)
        return;
    for (NSUInteger i = 0; i < _requirements.count; i++)
        [self updateRow:i];
    [_window center];
    [NSApp activateIgnoringOtherApps:YES];
    [_window makeKeyAndOrderFront:nil];
}

- (void)updateRow:(NSUInteger)index
{
    if (index >= _statusLabels.count)
        return;
    BOOL granted = _granted[index].boolValue;
    _statusLabels[index].stringValue = NSLocalizedString(granted ? @"permissions.granted" : @"permissions.missing", nil);
    _statusLabels[index].textColor = granted ? NSColor.systemGreenColor : NSColor.systemRedColor;
    _openButtons[index].hidden = granted;
}

- (void)buildWindow
{
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 460, 200) styleMask:NSWindowStyleMaskTitled
                                            backing:NSBackingStoreBuffered defer:YES];
    _window.title = NSLocalizedString(@"permissions.title", nil);
    _window.releasedWhenClosed = NO;
    // Normal level: the user toggles the switches in System Settings, which must not be covered.
    _window.level = NSNormalWindowLevel;
    _window.delegate = self;
    NSTextField *heading = [NSTextField wrappingLabelWithString:
        [NSString stringWithFormat:NSLocalizedString(@"permissions.message", nil), TMTAppDisplayName()]];
    NSMutableArray<NSView *> *rows = [NSMutableArray arrayWithObject:heading];
    NSMutableArray<NSTextField *> *labels = [NSMutableArray array];
    NSMutableArray<NSButton *> *buttons = [NSMutableArray array];
    for (NSUInteger i = 0; i <= _requirements.count; i++) {
        BOOL footer = i == _requirements.count;
        NSTextField *title = [NSTextField labelWithString:footer ? @"" : _requirements[i].title];
        title.font = [NSFont boldSystemFontOfSize:NSFont.systemFontSize];
        NSTextField *status = [NSTextField labelWithString:@""];
        NSButton *button = footer
            ? [NSButton buttonWithTitle:NSLocalizedString(@"permissions.quit", nil) target:NSApp
                                 action:@selector(terminate:)]
            : [NSButton buttonWithTitle:NSLocalizedString(@"permissions.open", nil) target:self
                                 action:@selector(openPane:)];
        button.tag = (NSInteger)i;
        NSView *spacer = [[NSView alloc] init];
        [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
        NSStackView *row = [NSStackView stackViewWithViews:@[ title, status, spacer, button ]];
        [rows addObject:row];
        if (!footer) {
            [labels addObject:status];
            [buttons addObject:button];
        }
    }
    _statusLabels = labels;
    _openButtons = buttons;
    NSStackView *stack = [NSStackView stackViewWithViews:rows];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 14;
    stack.edgeInsets = NSEdgeInsetsMake(20, 20, 20, 20);
    for (NSView *row in rows)
        [row.widthAnchor constraintEqualToConstant:420].active = YES;
    _window.contentView = stack;
}

- (void)openPane:(NSButton *)sender
{
    NSUInteger index = (NSUInteger)sender.tag;
    if (index < _requirements.count)
        TMTPrivacyOpenPane(_requirements[index].pane);
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    (void)sender;
    return self.allGranted;
}

@end
