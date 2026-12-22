// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermVault.h"

#import <LocalAuthentication/LocalAuthentication.h>
#import <Security/Security.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

NSErrorDomain const TermVaultErrorDomain = @"TermVaultErrorDomain";

static NSString *const kTouchIDDefaultsKey = @"term.vault.touchID";
static NSString *const kHostsFile = @"hosts.bin";
#define kVaultAlgorithm kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM
#define ASSERT_MAIN() dispatch_assert_queue(dispatch_get_main_queue())
enum { kMinEncodedHostBytes = 17 };  // 7 u16 lengths + u16 port + u8 auth, all strings empty

static NSError *vault_error(TermVaultError code)
{
    return [NSError errorWithDomain:TermVaultErrorDomain code:code userInfo:nil];
}

static void wipe(void *p, size_t n)
{
    if (p && n) memset_s(p, n, 0, n);
}

NSMutableData *TermSecretData(NSString *s)
{
    if (!s) return nil;
    NSUInteger n = [s lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    NSMutableData *data = [NSMutableData dataWithLength:n];
    NSUInteger used = 0;
    [s getBytes:data.mutableBytes maxLength:n usedLength:&used encoding:NSUTF8StringEncoding
        options:0 range:NSMakeRange(0, s.length) remainingRange:NULL];
    data.length = used;
    return data;
}

void TermWipeData(NSMutableData *d)
{
    if (!d) return;
    wipe(d.mutableBytes, d.length);
    d.length = 0;
}

/// Zeroes the bytes of an immutable CFData we own (its only reference) before release.
static void wipe_data(CFDataRef d)
{
    if (d) wipe((void *)(uintptr_t)CFDataGetBytePtr(d), (size_t)CFDataGetLength(d));
}

/// Maps a keychain OSStatus (not success / not-found) to a vault error.
static TermVaultError keychain_error(OSStatus s)
{
    return s == errSecUserCanceled ? TermVaultErrorCancelled : TermVaultErrorKeychainUnavailable;
}

@implementation TermVault {
    NSString *_bundleID;
    NSURL *_dir;
    NSUserDefaults *_defaults;
    NSArray<NSValue *> *_hosts;
    LAContext *_authContext;  // reused for the app session so Touch ID is asked once
    BOOL _unlocked;
    BOOL _authPending;
}

- (instancetype)initWithBundleID:(NSString *)bundleID supportDir:(NSURL *)dir defaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _bundleID = [bundleID copy];
        _dir = dir;
        _defaults = defaults;
        _hosts = @[];
    }
    return self;
}

- (void)dealloc
{
    [_authContext invalidate];
}

- (BOOL)isUnlocked { ASSERT_MAIN(); return _unlocked; }
- (NSArray<NSValue *> *)hosts { ASSERT_MAIN(); return _hosts; }

- (BOOL)requiresUserPresence { ASSERT_MAIN(); return [_defaults boolForKey:kTouchIDDefaultsKey]; }

- (void)setRequiresUserPresence:(BOOL)on
{
    ASSERT_MAIN();
    // Legacy-keychain mode: the flag only drives the app-level LAContext gate. No-op while locked.
    if (!_unlocked) return;
    [_defaults setBool:on forKey:kTouchIDDefaultsKey];
}

- (void)dropAuthContext
{
    [_authContext invalidate];
    _authContext = nil;
}

#pragma mark - Paths and Keychain queries

- (NSURL *)fileURL { return [_dir URLByAppendingPathComponent:kHostsFile]; }
- (NSData *)keyTag { return [[_bundleID stringByAppendingString:@".term.vaultkey"] dataUsingEncoding:NSUTF8StringEncoding]; }
- (NSString *)secretService { return [_bundleID stringByAppendingString:@".term"]; }

- (NSDictionary *)keyQuery
{
    return @{(id)kSecClass: (id)kSecClassKey,
             (id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
             (id)kSecAttrKeyClass: (id)kSecAttrKeyClassPrivate,
             (id)kSecAttrApplicationTag: [self keyTag]};
}

/// Returns the SecItemCopyMatching status; *key is +1 on success.
- (OSStatus)copyPrivateKey:(SecKeyRef *)key
{
    *key = NULL;
    NSMutableDictionary *q = [[self keyQuery] mutableCopy];
    q[(id)kSecReturnRef] = @YES;
    q[(id)kSecMatchLimit] = (id)kSecMatchLimitOne;
    CFTypeRef ref = NULL;
    OSStatus s = SecItemCopyMatching((__bridge CFDictionaryRef)q, &ref);
    if (s == errSecSuccess && !ref) s = errSecItemNotFound;
    if (s == errSecSuccess) *key = (SecKeyRef)ref;
    else if (ref) CFRelease(ref);
    return s;
}

- (SecKeyRef)createPrivateKey
{
    NSDictionary *attrs = @{(id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
                            (id)kSecAttrKeySizeInBits: @256,
                            (id)kSecPrivateKeyAttrs: @{(id)kSecAttrIsPermanent: @YES,
                                                       (id)kSecAttrApplicationTag: [self keyTag]}};
    CFErrorRef err = NULL;
    SecKeyRef key = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attrs, &err);
    if (err) CFRelease(err);
    return key;
}

- (NSDictionary *)secretQueryForHost:(NSString *)hostID kind:(NSString *)kind
{
    return @{(id)kSecClass: (id)kSecClassGenericPassword,
             (id)kSecAttrService: [self secretService],
             (id)kSecAttrAccount: [NSString stringWithFormat:@"%@/%@", hostID, kind]};
}

#pragma mark - File I/O

- (BOOL)ensureDir
{
    NSFileManager *fm = [NSFileManager defaultManager];
    if (![fm createDirectoryAtURL:_dir withIntermediateDirectories:YES
                       attributes:@{NSFilePosixPermissions: @0700} error:NULL]) return NO;
    return chmod(_dir.fileSystemRepresentation, 0700) == 0;
}

- (BOOL)writeAtomically:(NSData *)data
{
    if (![self ensureDir]) return NO;
    NSString *path = [self fileURL].path;
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof tmp, "%s.XXXXXX", path.fileSystemRepresentation) >= (int)sizeof tmp) return NO;
    int fd = mkstemp(tmp);
    if (fd < 0) return NO;
    BOOL ok = fchmod(fd, 0600) == 0;
    const unsigned char *p = data.bytes;
    size_t left = data.length;
    while (ok && left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { ok = NO; break; }
        p += w;
        left -= (size_t)w;
    }
    if (ok && fsync(fd) != 0) ok = NO;
    if (close(fd) != 0) ok = NO;
    if (ok && rename(tmp, path.fileSystemRepresentation) != 0) ok = NO;
    if (!ok) {
        unlink(tmp);
        return NO;
    }
    // Make the rename durable.
    int dfd = open(_dir.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    if (dfd < 0) return NO;
    ok = fsync(dfd) == 0;
    close(dfd);
    return ok;
}

/// Encodes and encrypts hosts with key's public half, then writes hosts.bin.
- (TermVaultError)writeHosts:(const TermHost *)hosts count:(int)n key:(SecKeyRef)priv
{
    size_t cap = 8 + (size_t)n * sizeof(TermHost) * 2;
    unsigned char *buf = calloc(1, cap);
    if (!buf) return TermVaultErrorIO;
    size_t len = term_host_encode(hosts, n, buf, cap);
    if (len == 0) {
        wipe(buf, cap);
        free(buf);
        return TermVaultErrorInvalidHost;
    }
    CFDataRef plain = CFDataCreateWithBytesNoCopy(NULL, buf, (CFIndex)len, kCFAllocatorNull);
    SecKeyRef pub = SecKeyCopyPublicKey(priv);
    CFDataRef cipher = NULL;
    if (plain && pub) cipher = SecKeyCreateEncryptedData(pub, kVaultAlgorithm, plain, NULL);
    if (pub) CFRelease(pub);
    if (plain) CFRelease(plain);
    wipe(buf, cap);
    free(buf);
    if (!cipher) return TermVaultErrorIO;
    BOOL ok = [self writeAtomically:(__bridge NSData *)cipher];
    CFRelease(cipher);
    return ok ? 0 : TermVaultErrorIO;
}

/// Decrypts and decodes hosts.bin into out (NSValue array). Returns 0 or an error code.
- (TermVaultError)readHostsWithKey:(SecKeyRef)priv into:(NSArray<NSValue *> *__autoreleasing *)out
{
    NSData *cipher = [NSData dataWithContentsOfURL:[self fileURL] options:0 error:NULL];
    if (!cipher) return TermVaultErrorIO;
    CFErrorRef err = NULL;
    CFDataRef plain = SecKeyCreateDecryptedData(priv, kVaultAlgorithm, (__bridge CFDataRef)cipher, &err);
    if (!plain) {
        TermVaultError rc = TermVaultErrorDecrypt;
        if (err) {
            CFIndex code = CFErrorGetCode(err);
            if (code == errSecUserCanceled) rc = TermVaultErrorCancelled;
            else if (code == errSecInteractionNotAllowed || code == errSecAuthFailed) rc = TermVaultErrorKeychainUnavailable;
            CFRelease(err);
        }
        return rc;
    }
    if (err) CFRelease(err);
    size_t len = (size_t)CFDataGetLength(plain);
    int max = len >= 8 ? (int)((len - 8) / kMinEncodedHostBytes) + 1 : 1;
    TermHost *hs = calloc((size_t)max, sizeof(TermHost));
    if (!hs) {
        wipe_data(plain);
        CFRelease(plain);
        return TermVaultErrorIO;
    }
    int n = term_host_decode(CFDataGetBytePtr(plain), len, hs, max);
    wipe_data(plain);
    CFRelease(plain);
    TermVaultError rc = 0;
    if (n < 0) {
        rc = TermVaultErrorCorrupt;
    } else {
        NSMutableArray *arr = [NSMutableArray arrayWithCapacity:(NSUInteger)n];
        for (int i = 0; i < n; i++) [arr addObject:[NSValue valueWithBytes:&hs[i] objCType:@encode(TermHost)]];
        *out = arr;
    }
    wipe(hs, (size_t)max * sizeof(TermHost));
    free(hs);
    return rc;
}

#pragma mark - Unlock

/// Opens the vault: creates key + empty vault on first run. Returns 0 or an error code.
- (TermVaultError)openVault:(NSArray<NSValue *> *__autoreleasing *)out
{
    BOOL fileExists = [[NSFileManager defaultManager] fileExistsAtPath:[self fileURL].path];
    SecKeyRef key = NULL;
    OSStatus s = [self copyPrivateKey:&key];
    if (s == errSecItemNotFound) {
        if (fileExists) return TermVaultErrorKeyMissing;
        key = [self createPrivateKey];
        if (!key) return TermVaultErrorKeychainUnavailable;
    } else if (s != errSecSuccess) {
        return keychain_error(s);
    }
    TermVaultError rc;
    if (fileExists) {
        rc = [self readHostsWithKey:key into:out];
    } else {
        rc = [self writeHosts:NULL count:0 key:key];
        if (rc == 0) *out = @[];
    }
    CFRelease(key);
    return rc;
}

- (void)finishUnlock:(void (^)(NSError *_Nullable))done
{
    NSArray<NSValue *> *loaded = nil;
    TermVaultError rc = [self openVault:&loaded];
    if (rc == 0) {
        _hosts = loaded;
        _unlocked = YES;
    }
    done(rc ? vault_error(rc) : nil);
}

- (void)unlockWithReason:(NSString *)reason completion:(void (^)(NSError *_Nullable))done
{
    ASSERT_MAIN();
    if (_unlocked) {
        dispatch_async(dispatch_get_main_queue(), ^{ done(nil); });
        return;
    }
    if (_authPending) {
        // Simpler than queueing: the caller retries after the pending prompt resolves.
        dispatch_async(dispatch_get_main_queue(), ^{ done(vault_error(TermVaultErrorLocked)); });
        return;
    }
    if (!self.requiresUserPresence) {
        dispatch_async(dispatch_get_main_queue(), ^{ [self finishUnlock:done]; });
        return;
    }
    if (!_authContext) _authContext = [[LAContext alloc] init];
    _authPending = YES;
    [_authContext evaluatePolicy:LAPolicyDeviceOwnerAuthentication
                 localizedReason:reason
                           reply:^(BOOL success, NSError *err) {
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_authPending = NO;
            if (self->_unlocked) {
                done(nil);
                return;
            }
            if (success) {
                [self finishUnlock:done];
                return;
            }
            TermVaultError rc = TermVaultErrorLocked;
            if ([err.domain isEqualToString:LAErrorDomain]) {
                switch (err.code) {
                case LAErrorUserCancel:
                case LAErrorSystemCancel:
                case LAErrorAppCancel:
                    rc = TermVaultErrorCancelled;
                    break;
                case LAErrorPasscodeNotSet:
                case LAErrorBiometryNotAvailable:
                case LAErrorBiometryNotEnrolled:
                case LAErrorNotInteractive:
                    rc = TermVaultErrorAuthUnavailable;
                    break;
                default:
                    break;
                }
            }
            // Drop a context whose evaluation failed so the next attempt asks again.
            [self dropAuthContext];
            done(vault_error(rc));
        });
    }];
}

#pragma mark - Hosts

- (BOOL)saveHosts:(const TermHost *)hosts count:(int)n error:(NSError **)error
{
    ASSERT_MAIN();
    TermVaultError rc = 0;
    if (!_unlocked) rc = TermVaultErrorLocked;
    else if (n < 0 || (n > 0 && !hosts)) rc = TermVaultErrorInvalidHost;
    for (int i = 0; rc == 0 && i < n; i++) {
        if (!term_host_valid(&hosts[i])) rc = TermVaultErrorInvalidHost;
    }
    SecKeyRef key = NULL;
    if (rc == 0) {
        OSStatus s = [self copyPrivateKey:&key];
        if (s == errSecItemNotFound) rc = TermVaultErrorKeyMissing;
        else if (s != errSecSuccess) rc = keychain_error(s);
    }
    if (rc == 0) rc = [self writeHosts:hosts count:n key:key];
    if (key) CFRelease(key);
    if (rc == 0) {
        NSMutableArray *arr = [NSMutableArray arrayWithCapacity:(NSUInteger)n];
        for (int i = 0; i < n; i++) [arr addObject:[NSValue valueWithBytes:&hosts[i] objCType:@encode(TermHost)]];
        _hosts = arr;
        return YES;
    }
    if (error) *error = vault_error(rc);
    return NO;
}

- (BOOL)resetVault:(NSError **)error
{
    ASSERT_MAIN();
    BOOL wasUnlocked = _unlocked;
    _hosts = @[];
    // An empty vault has nothing to protect: clearing the flag avoids an AuthUnavailable lockout.
    [_defaults removeObjectForKey:kTouchIDDefaultsKey];
    // Legacy keychain: SecItemDelete removes only one match per call (verified), so loop until
    // nothing matches. Bounded; only one key exists, secrets are at most 2 per host.
    // Best effort: keeps going after a failure, then reports it.
    BOOL deleteFailed = NO;
    OSStatus ds = errSecSuccess;
    for (int i = 0; i < 8 && (ds = SecItemDelete((__bridge CFDictionaryRef)[self keyQuery])) == errSecSuccess; i++) {}
    if (ds != errSecSuccess && ds != errSecItemNotFound) deleteFailed = YES;
    if (unlink([self fileURL].path.fileSystemRepresentation) != 0 && errno != ENOENT) deleteFailed = YES;
    NSDictionary *all = @{(id)kSecClass: (id)kSecClassGenericPassword, (id)kSecAttrService: [self secretService]};
    ds = errSecSuccess;
    for (int i = 0; i < 100000 && (ds = SecItemDelete((__bridge CFDictionaryRef)all)) == errSecSuccess; i++) {}
    if (ds != errSecSuccess && ds != errSecItemNotFound) deleteFailed = YES;
    NSArray<NSValue *> *loaded = nil;
    TermVaultError rc = [self openVault:&loaded];
    if (rc) {
        _unlocked = NO;
        if (error) *error = vault_error(rc);
        return NO;
    }
    _unlocked = wasUnlocked;  // lock state unchanged; a locked vault is unlocked by the caller
    if (wasUnlocked) _hosts = loaded;
    if (deleteFailed) {
        if (error) *error = vault_error(TermVaultErrorKeychainUnavailable);
        return NO;
    }
    return YES;
}

#pragma mark - Secrets

- (nullable NSMutableData *)secretDataForHost:(NSString *)hostID kind:(NSString *)kind
{
    ASSERT_MAIN();
    if (!_unlocked) return nil;
    NSMutableDictionary *q = [[self secretQueryForHost:hostID kind:kind] mutableCopy];
    q[(id)kSecReturnData] = @YES;
    q[(id)kSecMatchLimit] = (id)kSecMatchLimitOne;
    CFTypeRef ref = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &ref) != errSecSuccess || !ref) return nil;
    CFDataRef d = (CFDataRef)ref;
    NSMutableData *data = [NSMutableData dataWithBytes:CFDataGetBytePtr(d) length:(NSUInteger)CFDataGetLength(d)];
    wipe_data(d);
    CFRelease(d);
    return data;
}

- (BOOL)setSecretData:(nullable NSData *)secret forHost:(NSString *)hostID kind:(NSString *)kind
{
    ASSERT_MAIN();
    if (!_unlocked) return NO;
    NSDictionary *q = [self secretQueryForHost:hostID kind:kind];
    if (!secret) {
        OSStatus s = SecItemDelete((__bridge CFDictionaryRef)q);
        return s == errSecSuccess || s == errSecItemNotFound;
    }
    OSStatus s = SecItemUpdate((__bridge CFDictionaryRef)q,
                               (__bridge CFDictionaryRef)@{(id)kSecValueData: secret});
    if (s == errSecItemNotFound) {
        NSMutableDictionary *add = [q mutableCopy];
        add[(id)kSecValueData] = secret;
        s = SecItemAdd((__bridge CFDictionaryRef)add, NULL);
    }
    return s == errSecSuccess;
}

- (BOOL)deleteSecretsForHost:(NSString *)hostID
{
    ASSERT_MAIN();
    BOOL ok = YES;
    for (NSString *kind in @[@"password", @"passphrase"]) {
        OSStatus s = SecItemDelete((__bridge CFDictionaryRef)[self secretQueryForHost:hostID kind:kind]);
        if (s != errSecSuccess && s != errSecItemNotFound) ok = NO;
    }
    return ok;
}

@end
