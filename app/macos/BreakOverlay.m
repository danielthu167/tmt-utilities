// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakOverlay.h"

#import "BreakWindowSupport.h"
#import "TMTTheme.h"

static const CGFloat kCardWidth = 440;
static const CGFloat kCardPadding = 20;
static const CGFloat kDimAlpha = 0.45;

/// Dim background: absorbs clicks (they do nothing) without taking focus.
@interface BreakDimView : NSView
@end

@implementation BreakDimView

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;
}

- (void)mouseDown:(NSEvent *)event
{
    (void)event;
}

- (void)rightMouseDown:(NSEvent *)event
{
    (void)event;
}

@end

@implementation BreakOverlay {
    void (^_onAction)(BreakAction);
    BreakWindowSupport *_support;
    NSMutableArray<NSPanel *> *_panels;
    BreakNudgeView *_nudge;
    NSString *_message;
    BOOL _shown;
}

- (instancetype)initWithOnAction:(void (^)(BreakAction action))onAction
{
    if ((self = [super init])) {
        // The handler may close the overlay and release the panel whose button fired it: run it
        // after the button's action returns.
        void (^action)(BreakAction) = [onAction copy];
        _onAction = ^(BreakAction a) {
            if (action)
                dispatch_async(dispatch_get_main_queue(), ^{ action(a); });
        };
        _support = [[BreakWindowSupport alloc] init];
        _panels = [NSMutableArray array];
        _message = @"";
        [NSNotificationCenter.defaultCenter addObserver:self
                                               selector:@selector(screensChanged:)
                                                   name:NSApplicationDidChangeScreenParametersNotification
                                                 object:nil];
        [NSWorkspace.sharedWorkspace.notificationCenter addObserver:self
                                                           selector:@selector(screensChanged:)
                                                               name:NSWorkspaceDidWakeNotification
                                                             object:nil];
    }
    return self;
}

- (void)dealloc
{
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
    for (NSPanel *panel in _panels)
        [panel orderOut:nil];
}

- (BOOL)isShown
{
    return _shown;
}

- (NSString *)message
{
    return _message;
}

- (void)setMessage:(NSString *)message
{
    _message = [message copy];
    _nudge.message = _message;
}

- (void)showWithMessage:(NSString *)message
{
    self.message = message;
    if (_shown)
        return;
    _shown = YES;
    [_support pickScreen];
    [self buildPanelsFading:YES];
}

- (void)close
{
    _shown = NO;
    [self removePanels];
}

- (void)removePanels
{
    for (NSPanel *panel in _panels)
        [panel orderOut:nil];
    [_panels removeAllObjects];
    _nudge = nil;
}

/// Displays were added, removed or rearranged, or the Mac woke: rebuild on the new layout.
- (void)screensChanged:(NSNotification *)note
{
    (void)note;
    if (!_shown)
        return;
    [self removePanels];
    [self buildPanelsFading:NO];
}

- (void)buildPanelsFading:(BOOL)fade
{
    NSScreen *cardScreen = [_support chosenScreen];
    NSTimeInterval duration = fade ? BreakFadeDuration(0.8) : 0;
    for (NSScreen *screen in NSScreen.screens) {
        BreakQuietPanel *panel = [[BreakQuietPanel alloc]
            initWithContentRect:screen.frame
                      styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                        backing:NSBackingStoreBuffered
                          defer:NO];
        panel.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary
            | NSWindowCollectionBehaviorStationary
            | NSWindowCollectionBehaviorIgnoresCycle;
        [BreakWindowSupport applyLevelAndSpacesToWindow:panel];
        panel.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        panel.opaque = NO;
        panel.backgroundColor = [NSColor colorWithWhite:0 alpha:kDimAlpha];
        panel.hasShadow = NO;
        panel.hidesOnDeactivate = NO;
        panel.releasedWhenClosed = NO;
        panel.ignoresMouseEvents = NO;
        [panel setFrame:screen.frame display:NO];

        BreakDimView *dim = [[BreakDimView alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(screen.frame),
                                                                           NSHeight(screen.frame))];
        panel.contentView = dim;
        if (screen == cardScreen)
            [self addCardTo:dim];

        panel.alphaValue = duration > 0 ? 0 : 1;
        [panel orderFrontRegardless];
        [_panels addObject:panel];
    }
    if (duration > 0) {
        NSArray<NSPanel *> *panels = [_panels copy];
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = duration;
            for (NSPanel *panel in panels)
                panel.animator.alphaValue = 1;
        }];
    }
}

- (void)addCardTo:(NSView *)dim
{
    TMTCardView *card = [[TMTCardView alloc] init];
    card.translatesAutoresizingMaskIntoConstraints = NO;
    _nudge = [[BreakNudgeView alloc] initWithTitle:NSLocalizedString(@"break.overlay.title", nil)
                                          onAction:_onAction];
    _nudge.message = _message;
    [card addSubview:_nudge];
    [dim addSubview:card];
    [NSLayoutConstraint activateConstraints:@[
        [_nudge.topAnchor constraintEqualToAnchor:card.topAnchor constant:kCardPadding],
        [_nudge.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-kCardPadding],
        [_nudge.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:kCardPadding],
        [_nudge.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-kCardPadding],
        [card.widthAnchor constraintEqualToConstant:kCardWidth],
        [card.centerXAnchor constraintEqualToAnchor:dim.centerXAnchor],
        [card.centerYAnchor constraintEqualToAnchor:dim.centerYAnchor],
    ]];
}

@end
