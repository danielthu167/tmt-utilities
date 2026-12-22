// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "MicController.h"

#import <Carbon/Carbon.h>

#import "HotKeyCenter.h"
#import "TMTTheme.h"

#include "mic_platform.h"

static NSString *const kShortcut = @"mic.shortcut";
static NSString *const kUnmuteOnQuit = @"mic.unmuteOnQuit";
/// YES while the mute in effect was made by Mic (not by the user elsewhere).
/// Survives a crash, so relaunch re-asserts only Mic's own mute.
static NSString *const kMutedByApp = @"mic.mutedByApp";

typedef struct {
    UInt32 key, modifiers;
    const char *label;
} MicShortcut;

static const MicShortcut kShortcuts[] = {
    { kVK_ANSI_M, cmdKey | shiftKey, "⌘⇧M" },
    { kVK_ANSI_M, optionKey | cmdKey, "⌥⌘M" },
    { kVK_ANSI_M, controlKey | optionKey | cmdKey, "⌃⌥⌘M" },
};
static const NSInteger kShortcutCount = (NSInteger)(sizeof(kShortcuts) / sizeof(kShortcuts[0]));
static const NSInteger kShortcutTagBase = 400;

@interface MicController ()
- (void)refresh;
@end

static void on_mic_change(void *ctx)
{
    MicController *controller = (__bridge MicController *)ctx;
    [controller refresh];
}

@implementation MicController {
    NSUserDefaults *_defaults;
    UInt32 _token;
    BOOL _started;
    BOOL _muted;
    BOOL _hasInput;

    NSStackView *_sectionView;
    NSTextField *_stateLabel;
    NSPopUpButton *_shortcutPopup;
    NSButton *_quitBox;
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kShortcut: @0, kUnmuteOnQuit: @YES }];
    }
    return self;
}

- (void)dealloc
{
    if (_token)
        [HotKeyCenter.shared unregisterToken:_token];
    mic_platform_stop();
}

- (NSInteger)shortcutIndex
{
    NSInteger value = [_defaults integerForKey:kShortcut];
    return value >= 0 && value < kShortcutCount ? value : 0;
}

#pragma mark - Lifecycle

- (void)start
{
    if (!mic_platform_supported())
        return;
    mic_platform_start(on_mic_change, (__bridge void *)self);
    _started = YES;
    // Left muted by Mic (crash, or Unmute on Quit off): follow it again so new
    // devices get muted. A mute the user made elsewhere is only displayed.
    // Any device still muted counts: a mic plugged in while the app was down
    // is live, but Mic's intent stays and set_muted(1) covers it too.
    if ([_defaults boolForKey:kMutedByApp]) {
        if (mic_platform_any_muted())
            mic_platform_set_muted(1);
        else
            [_defaults setBool:NO forKey:kMutedByApp];
    }
    [self registerHotKey];
    [self refresh];
}

- (void)handleQuit
{
    // Only Mic's own mute is undone (a user's System Settings mute or volume 0
    // is left alone). Not gated on is_muted(): a partial state is unmuted too.
    if (mic_platform_supported() && [_defaults boolForKey:kUnmuteOnQuit] && [_defaults boolForKey:kMutedByApp]) {
        mic_platform_set_muted(0);
        [_defaults setBool:NO forKey:kMutedByApp];
    }
    mic_platform_stop();
}

#pragma mark - Hotkey

- (void)registerHotKey
{
    if (_token)
        [HotKeyCenter.shared unregisterToken:_token];
    const MicShortcut *s = &kShortcuts[[self shortcutIndex]];
    __weak MicController *weakSelf = self;
    _token = [HotKeyCenter.shared registerKeyCode:s->key carbonModifiers:s->modifiers
                                          handler:^{ [weakSelf toggle]; }];
    if (_token)
        return;
    NSString *label = @(s->label);   // UTF-8 label: never %s
    // Asynchronous: this can run during app launch, and a modal alert must not block startup.
    dispatch_async(dispatch_get_main_queue(), ^{
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = NSLocalizedString(@"alert.mic.hotkey.title", nil);
        alert.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.mic.hotkey.message", nil), label];
        [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
        [NSApp activateIgnoringOtherApps:YES];
        [alert runModal];
    });
}

#pragma mark - State

- (void)toggle
{
    if (!_hasInput)
        return;
    BOOL mute = !_muted;
    // -1: no controllable device, so Mic's intent did not change; -2 (some writes failed) still counts.
    if (mic_platform_set_muted(mute ? 1 : 0) != -1)
        [_defaults setBool:mute forKey:kMutedByApp];
    [self refresh];
}

/// Re-reads the devices; the shared icon and the section change only when
/// the state did.
- (void)refresh
{
    BOOL muted = mic_platform_is_muted() != 0;
    BOOL hasInput = mic_platform_has_input() != 0;
    if (muted == _muted && hasInput == _hasInput)
        return;
    _muted = muted;
    _hasInput = hasInput;
    [self refreshSection];
    if (self.statusChanged)
        self.statusChanged();
}

#pragma mark - Status source

/// Always shown when there is a mic (the robot icon's mouth): red while muted,
/// the robot's own cyan while on.
/// What the Hub's robot shows (its mouth), via HubLink.
- (HubAppState)hubState
{
    if (!_started || !_hasInput)
        return HUB_STATE_NONE;
    return _muted ? HUB_STATE_MIC_MUTED : HUB_STATE_MIC_LIVE;
}

- (nullable NSColor *)statusBadgeColor
{
    if (!_started || !_hasInput)
        return nil;
    return _muted ? NSColor.systemRedColor : [NSColor colorWithSRGBRed:0.20 green:0.85 blue:1.00 alpha:1];
}

- (nullable NSString *)statusDescription
{
    if (!_started || !_hasInput)
        return nil;
    return NSLocalizedString(_muted ? @"menu.mic.status.muted" : @"menu.mic.status.live", nil);
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.mic", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"mic" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    if (_sectionView)
        return _sectionView;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _sectionView = stack;

    _stateLabel = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);

    _shortcutPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = 0; i < kShortcutCount; i++) {
        [_shortcutPopup addItemWithTitle:@(kShortcuts[i].label)];
        _shortcutPopup.lastItem.tag = kShortcutTagBase + i;
    }
    _shortcutPopup.target = self;
    _shortcutPopup.action = @selector(selectShortcut:);

    _quitBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.mic.unmuteOnQuit", nil)
                                    target:self action:@selector(toggleUnmuteOnQuit:)];

    TMTThemeTint(_quitBox);

    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"mic", NSLocalizedString(@"window.section.mic", nil), _stateLabel));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"menu.mic.shortcut", nil), _shortcutPopup), _quitBox,
    ]));

    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    if (!_stateLabel)
        return;   // section not built yet
    _stateLabel.stringValue = NSLocalizedString(!mic_platform_supported() || !_hasInput ? @"menu.mic.noInput"
                                                : _muted ? @"menu.mic.status.muted" : @"menu.mic.status.live", nil);
    // A shortcut that failed to register (taken by another app) shows no selection.
    if (_token)
        [_shortcutPopup selectItemWithTag:kShortcutTagBase + [self shortcutIndex]];
    else
        [_shortcutPopup selectItem:nil];
    _quitBox.state = [_defaults boolForKey:kUnmuteOnQuit] ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)selectShortcut:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedTag - kShortcutTagBase forKey:kShortcut];
    [self registerHotKey];
    [self refreshSection];
}

- (void)toggleUnmuteOnQuit:(id)sender
{
    (void)sender;
    [_defaults setBool:![_defaults boolForKey:kUnmuteOnQuit] forKey:kUnmuteOnQuit];
    [self refreshSection];
}

@end
