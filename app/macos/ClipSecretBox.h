// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// Encrypts Password clips at rest and keys their dedupe hash. Two items in
/// the legacy login keychain, both named after the bundle id: a P-256 key for
/// ECIES (AES-GCM payload, same scheme as Term's vault) and 32 random bytes
/// for HMAC-SHA256. Keys are created on first use. Thread-safe.
@interface ClipSecretBox : NSObject

- (instancetype)initWithBundleID:(NSString *)bundleID NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Ciphertext, or nil when the key cannot be read or created.
- (nullable NSData *)encrypt:(NSData *)plain;
/// Plaintext, or nil when the key is missing or the data does not decrypt.
/// Never creates a key.
- (nullable NSData *)decrypt:(NSData *)cipher;
/// Keyed 64-bit hash of the plaintext (truncated HMAC-SHA256); NO when no key.
- (BOOL)hash:(NSData *)plain into:(uint64_t *)out;
/// Deletes both keychain items; the next encrypt/hash creates new ones.
- (void)deleteKeys;

@end

NS_ASSUME_NONNULL_END
