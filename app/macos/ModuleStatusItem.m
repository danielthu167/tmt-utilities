// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ModuleStatusItem.h"

static void *const kVisibleContext = (void *)&kVisibleContext;

@implementation TMTModuleStatusItem {
    NSStatusItem *_item;
    NSString *_symbol;
    NSString *_title;
    id<TMTStatusSource> _source;
    dispatch_block_t _onClick;
    NSFont *_defaultFont;   // the button's own font, put back when a title goes away
}

- (instancetype)initWithSymbol:(NSString *)symbol
                  autosaveName:(NSString *)name
                         title:(NSString *)title
                        source:(id<TMTStatusSource>)source
                       onClick:(dispatch_block_t)onClick
{
    if ((self = [super init])) {
        _symbol = [symbol copy];
        _title = [title copy];
        _source = source;
        _onClick = [onClick copy];
        _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        _item.autosaveName = name;
        _item.behavior = NSStatusItemBehaviorRemovalAllowed;   // ⌘-drag out to hide
        _item.button.target = self;
        _item.button.action = @selector(clicked:);
        _defaultFont = _item.button.font;
        // Every visibility change (⌘-drag, show, setVisible:) reaches onVisibleChange.
        [_item addObserver:self forKeyPath:@"visible" options:0 context:kVisibleContext];
        __weak TMTModuleStatusItem *weakSelf = self;
        _source.statusChanged = ^{ [weakSelf refresh]; };
        [self refresh];
    }
    return self;
}

- (void)dealloc
{
    [_item removeObserver:self forKeyPath:@"visible" context:kVisibleContext];
    _source.statusChanged = nil;
    [NSStatusBar.systemStatusBar removeStatusItem:_item];
}

- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id> *)change
                       context:(void *)context
{
    if (context != kVisibleContext) {
        [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
        return;
    }
    if (self.onVisibleChange)
        self.onVisibleChange(_item.visible);
}

- (void)refresh
{
    NSString *text = nil;
    if ([_source respondsToSelector:@selector(statusTitle)])
        text = [(id<TMTModuleStatusExtras>)_source statusTitle];
    NSStatusBarButton *button = _item.button;
    if (text.length) {
        if (_item.length != NSVariableStatusItemLength)
            _item.length = NSVariableStatusItemLength;
        button.image = nil;
        // Same size as the system clock (the menu bar font); fixed-width digits keep the width steady.
        CGFloat size = [NSFont menuBarFontOfSize:0].pointSize;
        NSFont *font = [NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightRegular];
        if (![button.font isEqual:font])
            button.font = font;
        if (![button.title isEqualToString:text])
            button.title = text;
    } else {
        // Icon only: the same look as a source without a title.
        if (_item.length != NSSquareStatusItemLength)
            _item.length = NSSquareStatusItemLength;
        if (button.title.length)
            button.title = @"";
        if (_defaultFont && ![button.font isEqual:_defaultFont])
            button.font = _defaultFont;
        [self refreshImage];
    }
    NSString *status = [_source statusDescription];
    button.toolTip = status.length ? status : _title;
    button.accessibilityLabel = button.toolTip;
}

- (void)refreshImage
{
    NSImage *image = [NSImage imageWithSystemSymbolName:_symbol accessibilityDescription:_title];
    NSColor *color = [_source statusBadgeColor];
    if (color) {
        image = [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[ color ]]];
        image.template = NO;
    } else {
        image.template = YES;
    }
    _item.button.image = image;
}

- (void)show
{
    [self setVisible:YES];
}

- (void)setVisible:(BOOL)visible
{
    if (_item.visible != visible)
        _item.visible = visible;
}

- (BOOL)isVisible
{
    return _item.visible;
}

- (void)clicked:(id)sender
{
    (void)sender;
    if ([_source respondsToSelector:@selector(statusItemClickedFromView:)] &&
        [(id<TMTModuleStatusExtras>)_source statusItemClickedFromView:_item.button])
        return;
    if (_onClick)
        _onClick();
}

@end
