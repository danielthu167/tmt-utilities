// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TMTTheme.h"

#import "SettingsSection.h"

static NSColor *TMTRGB(unsigned rgb)
{
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xff) / 255.0
                               green:((rgb >> 8) & 0xff) / 255.0
                                blue:(rgb & 0xff) / 255.0
                               alpha:1];
}

@implementation TMTTheme

+ (NSColor *)background { return TMTRGB(0x081328); }
+ (NSColor *)sidebar { return [TMTRGB(0x0a1731) colorWithAlphaComponent:0.85]; }
+ (NSColor *)card { return TMTRGB(0x0d1f45); }
+ (NSColor *)cardBorder { return TMTRGB(0x24508f); }
+ (NSColor *)accent { return TMTRGB(0x39e1ff); }
+ (NSColor *)primary { return TMTRGB(0x1f6bff); }
+ (NSColor *)trace { return TMTRGB(0x3b82f6); }
+ (NSColor *)textPrimary { return NSColor.whiteColor; }
+ (NSColor *)textSecondary { return TMTRGB(0x9fb8dc); }
+ (NSColor *)ledOff { return TMTRGB(0x3a4d70); }

+ (void)applyToWindow:(NSWindow *)window
{
    window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.styleMask |= NSWindowStyleMaskFullSizeContentView;
    window.titlebarAppearsTransparent = YES;
    window.titleVisibility = NSWindowTitleHidden;
    window.backgroundColor = TMTTheme.background;
}

@end

@implementation TMTCardView

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        self.layer.cornerRadius = 10;
        self.layer.borderWidth = 1;
        self.layer.masksToBounds = NO;
        self.layer.shadowColor = NSColor.blackColor.CGColor;
        self.layer.shadowOpacity = 0.45f;
        self.layer.shadowRadius = 6;
        self.layer.shadowOffset = CGSizeMake(0, -2);
        _borderColor = TMTTheme.cardBorder;
    }
    return self;
}

- (BOOL)wantsUpdateLayer
{
    return YES;
}

- (void)updateLayer
{
    self.layer.backgroundColor = TMTTheme.card.CGColor;
    self.layer.borderColor = _borderColor.CGColor;
}

- (void)setBorderColor:(NSColor *)borderColor
{
    _borderColor = borderColor;
    self.needsDisplay = YES;
}

@end

@implementation TMTButton {
    BOOL _ghost;
    BOOL _styling;   // applyStyle is setting the attributed title; setTitle: must not recurse
}

+ (instancetype)buttonWithTitle:(NSString *)title target:(id)target action:(SEL)action ghost:(BOOL)ghost
{
    TMTButton *button = [self buttonWithTitle:title target:target action:action];
    button->_ghost = ghost;
    button.bordered = NO;
    button.wantsLayer = YES;
    button.layer.cornerRadius = 6;
    button.font = [NSFont systemFontOfSize:12 weight:NSFontWeightSemibold];
    [button applyStyle];
    return button;
}

+ (instancetype)primaryButtonWithTitle:(NSString *)title target:(id)target action:(SEL)action
{
    return [self buttonWithTitle:title target:target action:action ghost:NO];
}

+ (instancetype)ghostButtonWithTitle:(NSString *)title target:(id)target action:(SEL)action
{
    return [self buttonWithTitle:title target:target action:action ghost:YES];
}

- (void)applyStyle
{
    NSColor *text = _ghost ? TMTTheme.accent : TMTTheme.textPrimary;
    _styling = YES;
    self.attributedTitle = [[NSAttributedString alloc] initWithString:self.title
                                                           attributes:@{ NSForegroundColorAttributeName: text,
                                                                         NSFontAttributeName: self.font }];
    _styling = NO;
    self.layer.backgroundColor = _ghost ? NSColor.clearColor.CGColor : TMTTheme.primary.CGColor;
    self.layer.borderWidth = _ghost ? 1 : 0;
    self.layer.borderColor = TMTTheme.accent.CGColor;
    self.alphaValue = self.enabled ? 1 : 0.4;
}

- (void)setEnabled:(BOOL)enabled
{
    [super setEnabled:enabled];
    [self applyStyle];
}

/// A plain title would drop the themed colour; restyle unless the factory is still building it.
- (void)setTitle:(NSString *)title
{
    [super setTitle:title];
    if (!_styling && self.layer)
        [self applyStyle];
}

/// Flat button: its layer is its whole frame, so layout aligns the visible edges.
- (NSEdgeInsets)alignmentRectInsets
{
    return NSEdgeInsetsZero;
}

- (NSSize)intrinsicContentSize
{
    NSSize size = super.intrinsicContentSize;
    return NSMakeSize(size.width + 18, MAX(size.height, 16) + 8);
}

@end

@implementation TMTStatusLED

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.wantsLayer = YES;
        self.layer.cornerRadius = 3.5;
        self.layer.shadowColor = TMTTheme.accent.CGColor;
        self.layer.shadowRadius = 4;
        self.layer.shadowOffset = CGSizeZero;
        self.translatesAutoresizingMaskIntoConstraints = NO;
        [self.widthAnchor constraintEqualToConstant:7].active = YES;
        [self.heightAnchor constraintEqualToConstant:7].active = YES;
        [self setOn:NO];
    }
    return self;
}

- (void)setOn:(BOOL)on
{
    _on = on;
    self.layer.backgroundColor = (on ? TMTTheme.accent : TMTTheme.ledOff).CGColor;
    self.layer.shadowOpacity = on ? 0.9f : 0;
}

@end

@implementation TMTSelectionRowView

- (void)drawSelectionInRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    NSRect r = NSInsetRect(self.bounds, 6, 1);
    NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:r xRadius:6 yRadius:6];
    NSGradient *fill = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithSRGBRed:0.06 green:0.23 blue:0.48 alpha:1]
                                                     endingColor:[NSColor colorWithSRGBRed:0.04 green:0.15 blue:0.31 alpha:1]];
    [fill drawInBezierPath:shape angle:0];
    [TMTTheme.accent setFill];
    NSRectFill(NSMakeRect(NSMinX(r), NSMinY(r) + 4, 2, NSHeight(r) - 8));
}

- (NSBackgroundStyle)interiorBackgroundStyle
{
    return NSBackgroundStyleNormal;
}

@end

NSTextField *TMTThemeLabel(NSString *text, CGFloat size, NSFontWeight weight, NSColor *color)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = [NSFont systemFontOfSize:size weight:weight];
    label.textColor = color;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    [label setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                    forOrientation:NSLayoutConstraintOrientationHorizontal];
    return label;
}

NSTextField *TMTThemeCardTitle(NSString *text)
{
    return TMTThemeLabel(text, 13, NSFontWeightSemibold, TMTTheme.textPrimary);
}

TMTCardView *TMTThemeCard(NSArray<NSView *> *views)
{
    static const CGFloat padding = 14.0;
    TMTCardView *card = [[TMTCardView alloc] init];
    NSStackView *stack = [[NSStackView alloc] init];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeWidth;
    stack.spacing = 8;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    for (NSView *view in views)
        TMTStackAddFullWidth(stack, view);
    [card addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:card.topAnchor constant:padding],
        [stack.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-padding],
        [stack.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:padding],
        [stack.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-padding],
    ]];
    return card;
}

NSView *TMTThemeSectionHeader(NSString *symbolName, NSString *title, NSTextField *_Nullable summary)
{
    NSImageSymbolConfiguration *config = [NSImageSymbolConfiguration configurationWithPointSize:28 weight:NSFontWeightRegular];
    NSImageView *icon = [NSImageView imageViewWithImage:
        [[NSImage imageWithSystemSymbolName:symbolName accessibilityDescription:nil] imageWithSymbolConfiguration:config]];
    icon.contentTintColor = TMTTheme.accent;
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    [icon.widthAnchor constraintEqualToConstant:32].active = YES;
    [icon.heightAnchor constraintEqualToConstant:32].active = YES;
    icon.wantsLayer = YES;
    icon.layer.masksToBounds = NO;
    icon.layer.shadowColor = TMTTheme.accent.CGColor;
    icon.layer.shadowRadius = 10;
    icon.layer.shadowOffset = CGSizeZero;
    icon.layer.shadowOpacity = 0.6f;

    NSTextField *name = TMTThemeLabel(title, 17, NSFontWeightSemibold, TMTTheme.textPrimary);
    NSStackView *text = [NSStackView stackViewWithViews:summary ? @[ name, summary ] : @[ name ]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 2;
    NSStackView *header = [NSStackView stackViewWithViews:@[ icon, text ]];
    header.alignment = NSLayoutAttributeCenterY;
    header.spacing = 14;
    return header;
}

void TMTThemeTint(NSButton *_Nullable button)
{
    if (!button)
        return;
    button.attributedTitle = [[NSAttributedString alloc] initWithString:button.title attributes:@{
        NSForegroundColorAttributeName: button.enabled ? TMTTheme.textPrimary : TMTTheme.textSecondary,
        NSFontAttributeName: button.font,
    }];
}

NSStackView *TMTThemeRow(NSString *text, NSView *control)
{
    NSStackView *row = [NSStackView stackViewWithViews:@[
        TMTThemeLabel(text, 13, NSFontWeightRegular, TMTTheme.textPrimary), control,
    ]];
    row.alignment = NSLayoutAttributeCenterY;
    row.spacing = 8;
    return row;
}

NSTextField *TMTThemeNote(NSString *text)
{
    NSTextField *note = [NSTextField wrappingLabelWithString:text];
    note.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    note.textColor = TMTTheme.textSecondary;
    return note;
}
