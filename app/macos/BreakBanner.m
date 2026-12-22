// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "BreakBanner.h"

#import "TMTTheme.h"

static const CGFloat kBannerWidth = 360;
static const CGFloat kBannerInset = 12;   // from the visible frame's top right corner
static const CGFloat kCardPadding = 16;

NSTimeInterval BreakFadeDuration(NSTimeInterval seconds)
{
    return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion ? 0 : seconds;
}

@implementation BreakQuietPanel

- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }

@end

/// The nudge panels never become key: a click must act at once.
@interface BreakNudgeButton : TMTButton
@end

@implementation BreakNudgeButton

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;
}

@end

@implementation BreakNudgeView {
    void (^_onAction)(BreakAction);
    NSTextField *_messageLabel;
}

- (instancetype)initWithTitle:(NSString *)title onAction:(void (^)(BreakAction action))onAction
{
    if ((self = [super initWithFrame:NSZeroRect])) {
        _onAction = [onAction copy];
        self.translatesAutoresizingMaskIntoConstraints = NO;

        NSTextField *titleLabel = [NSTextField labelWithString:title];
        titleLabel.font = [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];
        titleLabel.textColor = TMTTheme.textPrimary;

        _messageLabel = [NSTextField wrappingLabelWithString:@""];
        _messageLabel.font = [NSFont systemFontOfSize:13];
        _messageLabel.textColor = TMTTheme.textSecondary;
        _messageLabel.selectable = NO;

        NSButton *now = [BreakNudgeButton primaryButtonWithTitle:NSLocalizedString(@"break.action.now", nil)
                                                   target:self action:@selector(act:)];
        NSButton *snooze = [BreakNudgeButton ghostButtonWithTitle:NSLocalizedString(@"break.action.snooze", nil)
                                                    target:self action:@selector(act:)];
        NSButton *skip = [BreakNudgeButton ghostButtonWithTitle:NSLocalizedString(@"break.action.skip", nil)
                                                  target:self action:@selector(act:)];
        now.tag = BreakActionNow;
        snooze.tag = BreakActionSnooze;
        skip.tag = BreakActionSkip;
        for (NSButton *button in @[ now, snooze, skip ]) {
            button.keyEquivalent = @"";
            button.refusesFirstResponder = YES;
        }
        NSStackView *buttons = [NSStackView stackViewWithViews:@[ now, snooze, skip ]];
        buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        buttons.spacing = 8;

        NSStackView *stack = [NSStackView stackViewWithViews:@[ titleLabel, _messageLabel, buttons ]];
        stack.orientation = NSUserInterfaceLayoutOrientationVertical;
        stack.alignment = NSLayoutAttributeLeading;
        stack.spacing = 10;
        [stack setCustomSpacing:14 afterView:_messageLabel];
        stack.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:stack];
        [NSLayoutConstraint activateConstraints:@[
            [stack.topAnchor constraintEqualToAnchor:self.topAnchor],
            [stack.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
            [stack.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
            [stack.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
            [_messageLabel.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        ]];
    }
    return self;
}

- (NSString *)message
{
    return _messageLabel.stringValue;
}

- (void)setMessage:(NSString *)message
{
    if (![_messageLabel.stringValue isEqualToString:message])
        _messageLabel.stringValue = message;
}

- (void)act:(NSButton *)sender
{
    if (_onAction)
        _onAction((BreakAction)sender.tag);
}

@end

@implementation BreakBanner {
    BreakNudgeView *_nudge;
    TMTCardView *_card;
}

- (instancetype)initWithOnAction:(void (^)(BreakAction action))onAction
{
    if ((self = [super initWithContentRect:NSMakeRect(0, 0, kBannerWidth, 120)
                                 styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                   backing:NSBackingStoreBuffered
                                     defer:YES])) {
        self.level = NSStatusWindowLevel;
        self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces
            | NSWindowCollectionBehaviorFullScreenAuxiliary
            | NSWindowCollectionBehaviorStationary
            | NSWindowCollectionBehaviorIgnoresCycle;
        self.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        self.opaque = NO;
        self.backgroundColor = NSColor.clearColor;
        self.hasShadow = YES;
        self.hidesOnDeactivate = NO;
        self.releasedWhenClosed = NO;
        self.becomesKeyOnlyIfNeeded = YES;

        _card = [[TMTCardView alloc] initWithFrame:NSMakeRect(0, 0, kBannerWidth, 120)];
        _nudge = [[BreakNudgeView alloc] initWithTitle:NSLocalizedString(@"break.banner.title", nil)
                                              onAction:onAction];
        [_card addSubview:_nudge];
        [NSLayoutConstraint activateConstraints:@[
            [_nudge.topAnchor constraintEqualToAnchor:_card.topAnchor constant:kCardPadding],
            [_nudge.bottomAnchor constraintEqualToAnchor:_card.bottomAnchor constant:-kCardPadding],
            [_nudge.leadingAnchor constraintEqualToAnchor:_card.leadingAnchor constant:kCardPadding],
            [_nudge.trailingAnchor constraintEqualToAnchor:_card.trailingAnchor constant:-kCardPadding],
            [_nudge.widthAnchor constraintEqualToConstant:kBannerWidth - 2 * kCardPadding],
        ]];
        self.contentView = _card;
    }
    return self;
}

- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }

- (void)showWithMessage:(NSString *)message
{
    _nudge.message = message;
    [_card layoutSubtreeIfNeeded];
    NSSize size = NSMakeSize(kBannerWidth, ceil(_card.fittingSize.height));
    NSScreen *screen = NSScreen.mainScreen ?: NSScreen.screens.firstObject;
    NSRect visible = screen.visibleFrame;
    NSRect frame = NSMakeRect(NSMaxX(visible) - kBannerInset - size.width,
                              NSMaxY(visible) - kBannerInset - size.height, size.width, size.height);
    BOOL wasVisible = self.visible;
    [self setFrame:frame display:wasVisible];
    if (wasVisible)
        return;
    NSTimeInterval fade = BreakFadeDuration(0.3);
    self.alphaValue = fade > 0 ? 0 : 1;
    [self orderFrontRegardless];
    if (fade > 0) {
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *context) {
            context.duration = fade;
            self.animator.alphaValue = 1;
        }];
    }
}

@end
