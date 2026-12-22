// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "SettingsSection.h"

NS_ASSUME_NONNULL_BEGIN

/// The app window. Hub: sidebar of sections (General, Apps, About). Module apps: the module
/// fills the window (tabs when the product carries more than one), General and About sit
/// behind a gear in the title bar, and the window may go full screen.
/// Closing it keeps the app running in the menu bar.
@interface MainWindowController : NSWindowController <NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate>

- (instancetype)initWithSections:(NSArray<id<TMTSettingsSection>> *)sections;
- (void)showWindowAndActivate;
/// Selects section and shows the window; no-op for an unknown section.
- (void)showSection:(id<TMTSettingsSection>)section;

@end

@class TMTHubRemote;

/// Launch at Login + Quit.
@interface TMTGeneralSection : NSObject <TMTSettingsSection>
/// Hub only: hears which apps skipped a language restart.
@property (nonatomic, weak, nullable) TMTHubRemote *remote;
@end

/// App icon, name and version.
@interface TMTAboutSection : NSObject <TMTSettingsSection>
@end

NS_ASSUME_NONNULL_END
