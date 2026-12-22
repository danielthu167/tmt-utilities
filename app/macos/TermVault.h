// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "term_host.h"

NS_ASSUME_NONNULL_BEGIN

/* TermVault — the SSH host list, encrypted at rest, plus per-host secrets in the Keychain.
 *
 * Storage:
 *   - <supportDir>/hosts.bin: term_host_encode() output encrypted with the public half of a
 *     P-256 key (ECIES, kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM).
 *     Written atomically (temp file + rename), mode 0600, directory 0700.
 *   - The private key is a permanent Keychain key tagged "<bundle id>.term.vaultkey".
 *   - Secrets are kSecClassGenericPassword items, service "<bundle id>.term",
 *     account "<host id>/password" or "<host id>/passphrase".
 *
 * Keychain mode (deviation from the original design):
 *   The app is signed with a self-signed local identity and carries no application-identifier /
 *   keychain-access-groups entitlement, so the data protection keychain is unavailable
 *   (kSecUseDataProtectionKeychain -> errSecMissingEntitlement, -34018). The vault therefore
 *   uses the legacy file-based login keychain, where kSecAttrAccessible and SecAccessControl
 *   user presence are not honoured. Touch ID is an app-level gate instead: when
 *   requiresUserPresence is on, LAContext evaluatePolicy:LAPolicyDeviceOwnerAuthentication must
 *   succeed before the vault unlocks. One LAContext is reused for the app session. Toggling
 *   requiresUserPresence only flips the flag; the key and hosts.bin are unchanged.
 *
 * Secrets never go to logs, NSUserDefaults or plain files. Errors carry no user-facing text;
 * the UI localizes them from the code. Every public method must be called on the main queue
 * (asserted). Secrets are returned as NSMutableData, which the caller wipes (TermWipeData) once
 * done with it; the decoded host list (-hosts) stays in process memory until released.
 */

/// UTF-8 bytes of s in a new mutable buffer (the caller wipes it). nil for nil.
NSMutableData *_Nullable TermSecretData(NSString *_Nullable s);
/// Zeroes the bytes (memset_s) and sets length 0. nil is a no-op.
void TermWipeData(NSMutableData *_Nullable d);

extern NSErrorDomain const TermVaultErrorDomain;

typedef NS_ERROR_ENUM(TermVaultErrorDomain, TermVaultError) {
    TermVaultErrorKeyMissing = 1,   // hosts.bin exists but the vault key does not
    TermVaultErrorDecrypt = 2,
    TermVaultErrorCorrupt = 3,      // decrypted bytes failed to decode
    TermVaultErrorInvalidHost = 4,
    TermVaultErrorIO = 5,
    TermVaultErrorCancelled = 6,    // user cancelled authentication
    TermVaultErrorLocked = 7,       // operation before unlock, auth failed, or unlock already pending
    TermVaultErrorKeychainUnavailable = 8,  // keychain locked / interaction not allowed / other failure
    TermVaultErrorAuthUnavailable = 9,      // no passcode, biometry unavailable/not enrolled, not interactive
};

@interface TermVault : NSObject

/// defaults holds only the Touch ID flag (key "term.vault.touchID").
- (instancetype)initWithBundleID:(NSString *)bundleID
                      supportDir:(NSURL *)dir
                        defaults:(NSUserDefaults *)defaults NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

@property (readonly, getter=isUnlocked) BOOL unlocked;
/// Persisted as a flag only. Setting it while locked is a silent no-op.
@property (nonatomic) BOOL requiresUserPresence;

/// Loads hosts.bin (creates key + empty vault on first run). Completion runs on the main queue.
/// Already unlocked: completes with nil at once, no re-read. A call while a Touch ID evaluation
/// is pending completes with TermVaultErrorLocked (no queueing).
- (void)unlockWithReason:(NSString *)reason completion:(void (^)(NSError *_Nullable error))done;

@property (readonly) NSArray<NSValue *> *hosts;  // TermHost structs (@encode(TermHost))
- (BOOL)saveHosts:(const TermHost *_Nullable)hosts count:(int)n error:(NSError **)error;
/// Deletes the key, hosts.bin and every secret for this service, then creates a new empty vault.
/// Clears the Touch ID flag (an empty vault has nothing to protect; this avoids an
/// AuthUnavailable lockout). Does not change the lock state: a locked vault stays locked and
/// the caller unlocks it afterwards. A delete failure other than not-found still finishes the
/// reset as far as it can, then returns NO with TermVaultErrorKeychainUnavailable.
/// User-confirmed only.
- (BOOL)resetVault:(NSError **)error;

/// kind: "password" | "passphrase". nil when locked or absent. The caller wipes the result.
- (nullable NSMutableData *)secretDataForHost:(NSString *)hostID kind:(NSString *)kind;
/// nil deletes. NO when locked or on Keychain failure. The Keychain copies secret; the caller
/// still owns and wipes its own buffer.
- (BOOL)setSecretData:(nullable NSData *)secret forHost:(NSString *)hostID kind:(NSString *)kind;
/// YES when both kinds are gone (deleted or absent).
- (BOOL)deleteSecretsForHost:(NSString *)hostID;

@end

NS_ASSUME_NONNULL_END
