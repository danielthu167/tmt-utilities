// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "RecPanel.h"

/// HUD background the user can grab anywhere (outside the controls) to move the panel.
@interface RecPanelBackground : NSVisualEffectView
@end

@implementation RecPanelBackground

- (BOOL)mouseDownCanMoveWindow
{
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;
}

- (void)mouseDown:(NSEvent *)event
{
    [self.window performWindowDragWithEvent:event];
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    for (NSTrackingArea *area in self.trackingAreas)
        [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc]
                              initWithRect:NSZeroRect
                                   options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
                                           NSTrackingActiveAlways | NSTrackingInVisibleRect
                                     owner:self
                                  userInfo:nil]];
}

- (void)notifyHover
{
    RecPanel *panel = (RecPanel *)self.window;
    if (panel.onHover)
        panel.onHover();
}

- (void)mouseEntered:(NSEvent *)event
{
    (void)event;
    [self notifyHover];
}

- (void)mouseMoved:(NSEvent *)event
{
    (void)event;
    [self notifyHover];
}

@end

@implementation RecPanel {
    NSSegmentedControl *_modeControl;
    NSButton *_systemBox, *_micBox, *_recordButton, *_closeButton;
    NSTextField *_summary;
}

- (instancetype)initWithMode:(RecMode)mode systemAudio:(BOOL)sys microphone:(BOOL)mic
{
    self = [super initWithContentRect:NSMakeRect(0, 0, 640, 56)
                            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView |
                                      NSWindowStyleMaskUtilityWindow
                              backing:NSBackingStoreBuffered
                                defer:NO];
    if (!self)
        return nil;
    _mode = mode;
    _systemAudio = sys;
    _microphone = mic;
    self.titlebarAppearsTransparent = YES;
    self.titleVisibility = NSWindowTitleHidden;
    self.movableByWindowBackground = YES;
    // Above Snap's selection overlays (shielding level) so it stays usable while picking.
    self.level = CGShieldingWindowLevel() + 1;
    self.releasedWhenClosed = NO;
    self.hidesOnDeactivate = NO;
    self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    for (NSWindowButton b = NSWindowCloseButton; b <= NSWindowZoomButton; b++)
        [self standardWindowButton:b].hidden = YES;

    RecPanelBackground *background = [[RecPanelBackground alloc] init];
    background.material = NSVisualEffectMaterialHUDWindow;
    // Within-window: blending with what is behind would pick up the selection overlay's dimming.
    background.blendingMode = NSVisualEffectBlendingModeWithinWindow;
    background.state = NSVisualEffectStateActive;
    self.contentView = background;

    _modeControl = [NSSegmentedControl segmentedControlWithLabels:@[
        NSLocalizedString(@"rec.panel.screen", nil),
        NSLocalizedString(@"rec.panel.window", nil),
        NSLocalizedString(@"rec.panel.area", nil),
    ] trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(modeChanged:)];
    _modeControl.selectedSegment = mode;

    _systemBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.rec.systemAudio", nil)
                                      target:self action:@selector(audioChanged:)];
    _systemBox.state = sys ? NSControlStateValueOn : NSControlStateValueOff;
    _micBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.rec.microphone", nil)
                                   target:self action:@selector(audioChanged:)];
    _micBox.state = mic ? NSControlStateValueOn : NSControlStateValueOff;

    _summary = [NSTextField labelWithString:@""];
    _summary.textColor = NSColor.secondaryLabelColor;
    _summary.lineBreakMode = NSLineBreakByTruncatingTail;
    [_summary setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                       forOrientation:NSLayoutConstraintOrientationHorizontal];
    [_summary.widthAnchor constraintGreaterThanOrEqualToConstant:120].active = YES;

    _recordButton = [NSButton buttonWithTitle:[NSString stringWithFormat:@"%@ (↩)", NSLocalizedString(@"rec.panel.record", nil)]
                                       target:self action:@selector(record:)];
    _recordButton.keyEquivalent = @"\r";
    _closeButton = [NSButton buttonWithTitle:[NSString stringWithFormat:@"%@ (esc)", NSLocalizedString(@"rec.panel.close", nil)]
                                      target:self action:@selector(close:)];
    _closeButton.keyEquivalent = @"\e";

    NSStackView *row = [NSStackView stackViewWithViews:@[ _modeControl, _systemBox, _micBox, _summary,
                                                          _recordButton, _closeButton ]];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing = 16;
    // Generous margins: empty HUD space to grab and drag without hitting a control.
    row.edgeInsets = NSEdgeInsetsMake(24, 32, 24, 32);
    row.translatesAutoresizingMaskIntoConstraints = NO;
    [background addSubview:row];
    [NSLayoutConstraint activateConstraints:@[
        [row.leadingAnchor constraintEqualToAnchor:background.leadingAnchor],
        [row.trailingAnchor constraintEqualToAnchor:background.trailingAnchor],
        [row.topAnchor constraintEqualToAnchor:background.topAnchor],
        [row.bottomAnchor constraintEqualToAnchor:background.bottomAnchor],
    ]];
    [self setContentSize:row.fittingSize];
    [self setTargetSummary:nil];
    return self;
}

- (BOOL)canBecomeKeyWindow
{
    return YES;
}

- (void)setTargetSummary:(nullable NSString *)text
{
    if (text.length) {
        _summary.stringValue = text;
        return;
    }
    static NSString *const hints[] = { @"rec.panel.hint.screen", @"rec.panel.hint.window", @"rec.panel.hint.area" };
    _summary.stringValue = NSLocalizedString(hints[_mode], nil);
}

- (void)setRecordEnabled:(BOOL)enabled
{
    _recordButton.enabled = enabled;
}

- (void)modeChanged:(NSSegmentedControl *)sender
{
    NSInteger selected = sender.selectedSegment;
    if (selected < RecModeScreen || selected > RecModeArea)
        return;
    _mode = (RecMode)selected;
    if (self.onModeChange)
        self.onModeChange(_mode);
}

- (void)audioChanged:(id)sender
{
    (void)sender;
    _systemAudio = _systemBox.state == NSControlStateValueOn;
    _microphone = _micBox.state == NSControlStateValueOn;
    if (self.onAudioChange)
        self.onAudioChange(_systemAudio, _microphone);
}

- (void)record:(id)sender
{
    (void)sender;
    if (_recordButton.enabled && self.onRecord)
        self.onRecord();
}

- (void)close:(id)sender
{
    (void)sender;
    if (self.onClose)
        self.onClose();
}

- (void)cancelOperation:(id)sender
{
    [self close:sender];
}

@end
