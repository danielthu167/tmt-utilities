// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Reset to Defaults (started from the Hub): every TMT app back to its first-install settings.
/// User data stays: files under Application Support, the keychain, and the settings keys
/// hub_reset_keeps_key() names.

/// Removes every settings key of bundleId except the kept ones. Works on another app's settings
/// while that app is not running.
void TMTResetClearDefaults(NSString *bundleId);

/// Unregisters this app's Launch at Login in any registered state (also awaiting approval).
void TMTResetForgetLoginItem(void);

/// When argv holds HUB_RESET_ARG: clears this app's settings, forgets its Launch at Login, writes
/// HUB_RESET_DONE_KEY for the Hub and returns YES, so main() exits before any window, hotkey or
/// permission request. NO otherwise.
BOOL TMTResetHandleLaunch(int argc, const char *_Nullable const argv[_Nullable]);

NS_ASSUME_NONNULL_END
