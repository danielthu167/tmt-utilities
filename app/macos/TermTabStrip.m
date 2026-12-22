// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermTabStrip.h"

#import "TMTTheme.h"

@implementation TermTabStrip {
    NSStackView *_row;
    NSMutableDictionary<NSString *, NSStackView *> *_tabs;
    NSMutableDictionary<NSString *, NSButton *> *_titles;
    NSString *_selected;
}

- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _tabs = [NSMutableDictionary dictionary];
        _titles = [NSMutableDictionary dictionary];
        _row = [[NSStackView alloc] init];
        _row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        _row.spacing = 4;
        _row.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:_row];
        [NSLayoutConstraint activateConstraints:@[
            [_row.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
            [_row.trailingAnchor constraintLessThanOrEqualToAnchor:self.trailingAnchor],
            [_row.topAnchor constraintEqualToAnchor:self.topAnchor],
            [_row.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
            [self.heightAnchor constraintEqualToConstant:26],
        ]];
    }
    return self;
}

- (NSString *)selectedIdentifier
{
    return _selected;
}

- (void)addTabWithTitle:(NSString *)title identifier:(NSString *)identifier
{
    if (_tabs[identifier])
        return;
    NSButton *titleButton = [NSButton buttonWithTitle:title target:self action:@selector(tabClicked:)];
    titleButton.bezelStyle = NSBezelStyleRecessed;
    titleButton.buttonType = NSButtonTypePushOnPushOff;
    titleButton.identifier = identifier;
    titleButton.lineBreakMode = NSLineBreakByTruncatingTail;
    [titleButton.widthAnchor constraintLessThanOrEqualToConstant:180].active = YES;

    NSButton *close = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:
                                                     NSLocalizedString(@"term.ssh.closeTab", nil)]
                                          target:self action:@selector(closeClicked:)];
    close.bordered = NO;
    close.identifier = identifier;
    close.toolTip = NSLocalizedString(@"term.ssh.closeTab", nil);

    NSStackView *tab = [NSStackView stackViewWithViews:@[ titleButton, close ]];
    tab.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    tab.spacing = 0;
    _tabs[identifier] = tab;
    _titles[identifier] = titleButton;
    [_row addArrangedSubview:tab];
}

- (void)removeTabWithIdentifier:(NSString *)identifier
{
    NSStackView *tab = _tabs[identifier];
    if (!tab)
        return;
    [_row removeArrangedSubview:tab];
    [tab removeFromSuperview];
    [_tabs removeObjectForKey:identifier];
    [_titles removeObjectForKey:identifier];
    if ([_selected isEqualToString:identifier])
        _selected = nil;
}

- (void)setTitle:(NSString *)title forIdentifier:(NSString *)identifier
{
    _titles[identifier].title = title;
}

- (void)selectTabWithIdentifier:(NSString *)identifier
{
    _selected = identifier;
    [_titles enumerateKeysAndObjectsUsingBlock:^(NSString *key, NSButton *button, BOOL *stop) {
        (void)stop;
        button.state = [key isEqualToString:identifier] ? NSControlStateValueOn : NSControlStateValueOff;
    }];
}

- (void)tabClicked:(NSButton *)sender
{
    [self selectTabWithIdentifier:sender.identifier];
    if (self.onSelect)
        self.onSelect(sender.identifier);
}

- (void)closeClicked:(NSButton *)sender
{
    if (self.onClose)
        self.onClose(sender.identifier);
}

@end
