// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

NS_ASSUME_NONNULL_BEGIN

/// One sidebar entry of the main window.
@protocol TMTSettingsSection <NSObject>
- (NSString *)sectionTitle;          // localized
- (NSImage *)sectionIcon;            // SF Symbol
- (NSView *)sectionView;             // built once, reused
- (void)refreshSection;              // re-read state before showing
@optional
- (BOOL)sectionFillsWidth;           // YES: stretched to the content width (default: natural width)
- (BOOL)sectionFillsHeight;          // YES: bottom pinned to the content area (default: natural height)
@end

/// Root view for a section: vertical, leading-aligned. The window pins it to
/// the top of the content area.
static inline NSStackView *TMTSectionStack(void)
{
    NSStackView *stack = [[NSStackView alloc] init];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 10;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    return stack;
}

/// Adds view to a vertical stack, stretched to the stack's full width.
static inline void TMTStackAddFullWidth(NSStackView *stack, NSView *view)
{
    [stack addArrangedSubview:view];
    [view.widthAnchor constraintEqualToAnchor:stack.widthAnchor
                                     constant:-(stack.edgeInsets.left + stack.edgeInsets.right)].active = YES;
}

/// Bold group heading inside a section.
static inline NSTextField *TMTSectionHeading(NSString *text)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = [NSFont systemFontOfSize:NSFont.systemFontSize weight:NSFontWeightSemibold];
    return label;
}

/// "Label: [control]" on one line.
static inline NSStackView *TMTSectionRow(NSString *text, NSView *control)
{
    NSStackView *row = [NSStackView stackViewWithViews:@[ [NSTextField labelWithString:text], control ]];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing = 8;
    return row;
}

NS_ASSUME_NONNULL_END
