// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// "Circuit Navy": the shared always-dark look of every TMT app window.
@interface TMTTheme : NSObject
@property (class, readonly) NSColor *background;     // window
@property (class, readonly) NSColor *sidebar;
@property (class, readonly) NSColor *card;
@property (class, readonly) NSColor *cardBorder;
@property (class, readonly) NSColor *accent;         // cyan
@property (class, readonly) NSColor *primary;        // blue buttons
@property (class, readonly) NSColor *trace;          // circuit traces
@property (class, readonly) NSColor *textPrimary;
@property (class, readonly) NSColor *textSecondary;
@property (class, readonly) NSColor *ledOff;

/// DarkAqua, transparent title bar, full-size content, navy background.
+ (void)applyToWindow:(NSWindow *)window;
@end

/// Rounded navy card with a border and a soft shadow.
@interface TMTCardView : NSView
@property (nonatomic, strong) NSColor *borderColor;
@end

/// Flat rounded button: primary (filled blue) or ghost (cyan outline).
@interface TMTButton : NSButton
+ (instancetype)primaryButtonWithTitle:(NSString *)title target:(nullable id)target action:(nullable SEL)action;
+ (instancetype)ghostButtonWithTitle:(NSString *)title target:(nullable id)target action:(nullable SEL)action;
@end

/// 7 pt status dot: glowing cyan when on, muted when off.
@interface TMTStatusLED : NSView
@property (nonatomic, getter=isOn) BOOL on;
@end

/// Selected table row: navy gradient with a cyan bar on the leading edge.
@interface TMTSelectionRowView : NSTableRowView
@end

/// Single-line label that truncates at the tail and gives way when space is short.
NSTextField *TMTThemeLabel(NSString *text, CGFloat size, NSFontWeight weight, NSColor *color);

/// Card heading: 13 pt semibold, primary text colour.
NSTextField *TMTThemeCardTitle(NSString *text);

/// Card holding views stacked top-down at full width.
TMTCardView *TMTThemeCard(NSArray<NSView *> *views);

/// Section header: accent-glowing SF Symbol, the title and an optional accent summary line.
NSView *TMTThemeSectionHeader(NSString *symbolName, NSString *title, NSTextField *_Nullable summary);

/// Redraws a checkbox or radio title in the theme's text colour (secondary while disabled).
/// Call again after changing `enabled`. Does nothing for nil (a section not built yet).
void TMTThemeTint(NSButton *_Nullable button);

/// "Label  [control]" on one line; the control keeps its natural width.
NSStackView *TMTThemeRow(NSString *text, NSView *control);

/// Wrapping small note in the secondary text colour.
NSTextField *TMTThemeNote(NSString *text);

NS_ASSUME_NONNULL_END
