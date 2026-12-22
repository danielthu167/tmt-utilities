// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipSecretBox.h"

#import <CommonCrypto/CommonHMAC.h>
#import <Security/Security.h>

#include <string.h>

#define kClipAlgorithm kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM
enum { kHashKeyBytes = 32 };

static void wipe(void *p, size_t n)
{
    if (p && n) memset_s(p, n, 0, n);
}

@implementation ClipSecretBox {
    NSString *_bundleID;
    SecKeyRef _privateKey;      // cached once read or created; guarded by self
    NSMutableData *_hashKey;    // cached; guarded by self
}

- (instancetype)initWithBundleID:(NSString *)bundleID
{
    if ((self = [super init]))
        _bundleID = [bundleID copy];
    return self;
}

- (void)dealloc
{
    if (_privateKey)
        CFRelease(_privateKey);
    if (_hashKey)
        wipe(_hashKey.mutableBytes, _hashKey.length);
}

#pragma mark - Keychain

- (NSData *)keyTag
{
    return [[_bundleID stringByAppendingString:@".clip.secretkey"] dataUsingEncoding:NSUTF8StringEncoding];
}

- (NSDictionary *)keyQuery
{
    return @{(id)kSecClass: (id)kSecClassKey,
             (id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
             (id)kSecAttrKeyClass: (id)kSecAttrKeyClassPrivate,
             (id)kSecAttrApplicationTag: [self keyTag]};
}

- (NSDictionary *)hashKeyQuery
{
    return @{(id)kSecClass: (id)kSecClassGenericPassword,
             (id)kSecAttrService: [_bundleID stringByAppendingString:@".clip"],
             (id)kSecAttrAccount: @"hashkey"};
}

/// Caller holds @synchronized(self).
- (SecKeyRef)privateKeyCreating:(BOOL)create
{
    if (_privateKey)
        return _privateKey;
    NSMutableDictionary *q = [[self keyQuery] mutableCopy];
    q[(id)kSecReturnRef] = @YES;
    q[(id)kSecMatchLimit] = (id)kSecMatchLimitOne;
    CFTypeRef ref = NULL;
    OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)q, &ref);
    if (status == errSecSuccess && ref) {
        _privateKey = (SecKeyRef)ref;
        return _privateKey;
    }
    if (ref)
        CFRelease(ref);
    // Only a key that does not exist is created: a denied prompt or a locked
    // keychain must not leave a second key under the same tag.
    if (!create || status != errSecItemNotFound)
        return NULL;
    NSDictionary *attrs = @{(id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
                            (id)kSecAttrKeySizeInBits: @256,
                            (id)kSecPrivateKeyAttrs: @{(id)kSecAttrIsPermanent: @YES,
                                                       (id)kSecAttrApplicationTag: [self keyTag]}};
    CFErrorRef err = NULL;
    _privateKey = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attrs, &err);
    if (err)
        CFRelease(err);
    return _privateKey;
}

/// Caller holds @synchronized(self).
- (NSData *)hashKeyCreating:(BOOL)create
{
    if (_hashKey)
        return _hashKey;
    NSMutableDictionary *q = [[self hashKeyQuery] mutableCopy];
    q[(id)kSecReturnData] = @YES;
    q[(id)kSecMatchLimit] = (id)kSecMatchLimitOne;
    CFTypeRef ref = NULL;
    OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)q, &ref);
    if (status == errSecSuccess && ref &&
        CFGetTypeID(ref) == CFDataGetTypeID() && CFDataGetLength((CFDataRef)ref) == kHashKeyBytes) {
        _hashKey = [NSMutableData dataWithData:(__bridge NSData *)ref];
        CFRelease(ref);
        return _hashKey;
    }
    if (ref)
        CFRelease(ref);
    if (!create || status != errSecItemNotFound)
        return nil;   // unreadable is not missing: never replace a key we could not read
    NSMutableData *key = [NSMutableData dataWithLength:kHashKeyBytes];
    if (SecRandomCopyBytes(kSecRandomDefault, kHashKeyBytes, key.mutableBytes) != errSecSuccess)
        return nil;
    NSMutableDictionary *add = [[self hashKeyQuery] mutableCopy];
    add[(id)kSecValueData] = key;
    if (SecItemAdd((__bridge CFDictionaryRef)add, NULL) != errSecSuccess) {
        wipe(key.mutableBytes, key.length);
        return nil;
    }
    _hashKey = key;
    return _hashKey;
}

#pragma mark - API

- (nullable NSData *)encrypt:(NSData *)plain
{
    SecKeyRef pub = NULL;
    @synchronized(self) {
        SecKeyRef priv = [self privateKeyCreating:YES];
        pub = priv ? SecKeyCopyPublicKey(priv) : NULL;
    }
    if (!pub)
        return nil;
    CFErrorRef err = NULL;
    CFDataRef cipher = SecKeyCreateEncryptedData(pub, kClipAlgorithm, (__bridge CFDataRef)plain, &err);
    CFRelease(pub);
    if (err)
        CFRelease(err);
    return cipher ? (__bridge_transfer NSData *)cipher : nil;
}

- (nullable NSData *)decrypt:(NSData *)cipher
{
    SecKeyRef priv = NULL;
    @synchronized(self) {
        priv = [self privateKeyCreating:NO];
        if (priv)
            CFRetain(priv);
    }
    if (!priv)
        return nil;
    CFErrorRef err = NULL;
    CFDataRef plain = SecKeyCreateDecryptedData(priv, kClipAlgorithm, (__bridge CFDataRef)cipher, &err);
    CFRelease(priv);
    if (err)
        CFRelease(err);
    return plain ? (__bridge_transfer NSData *)plain : nil;
}

- (BOOL)hash:(NSData *)plain into:(uint64_t *)out
{
    unsigned char mac[CC_SHA256_DIGEST_LENGTH];
    @synchronized(self) {
        NSData *key = [self hashKeyCreating:YES];
        if (!key)
            return NO;
        CCHmac(kCCHmacAlgSHA256, key.bytes, key.length, plain.bytes, plain.length, mac);
    }
    uint64_t v = 0;
    for (int i = 0; i < 8; i++)
        v |= (uint64_t)mac[i] << (8 * i);
    wipe(mac, sizeof(mac));
    *out = v;
    return YES;
}

- (void)deleteKeys
{
    @synchronized(self) {
        if (_privateKey) {
            CFRelease(_privateKey);
            _privateKey = NULL;
        }
        if (_hashKey) {
            wipe(_hashKey.mutableBytes, _hashKey.length);
            _hashKey = nil;
        }
        // Legacy keychain: SecItemDelete removes one match per call, so loop.
        for (int i = 0; i < 8 && SecItemDelete((__bridge CFDictionaryRef)[self keyQuery]) == errSecSuccess; i++) {}
        for (int i = 0; i < 8 && SecItemDelete((__bridge CFDictionaryRef)[self hashKeyQuery]) == errSecSuccess; i++) {}
    }
}

@end
