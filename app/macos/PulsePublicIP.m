// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulsePublicIP.h"

static const NSTimeInterval kCacheSeconds = 300;

@implementation PulsePublicIPResult
@end

/// Beta builds talk to the beta server; the bundle id is fixed per channel at build time.
static NSString *whoami_url(void)
{
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier ?: @"";
    NSString *base = [bundleID hasSuffix:@".beta"] ? @"https://beta.smartconnect.tmtelectronic.com"
                                                    : @"https://smartconnect.tmtelectronic.com";
    return [base stringByAppendingString:@"/api/v1/whoami"];
}

static NSString *json_string(NSDictionary *json, NSString *key)
{
    id value = json[key];
    return [value isKindOfClass:NSString.class] && [value length] > 0 ? value : nil;
}

@implementation PulsePublicIP {
    NSURLSession *_session;
    NSURLSessionDataTask *_task;
    void (^_pending)(PulsePublicIPResult *);
    PulsePublicIPResult *_cached;
    NSTimeInterval _fetchedAt;   // systemUptime (monotonic)
}

- (instancetype)init
{
    if ((self = [super init])) {
        NSURLSessionConfiguration *config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        config.timeoutIntervalForRequest = 5;
        config.timeoutIntervalForResource = 5;
        config.HTTPShouldSetCookies = NO;
        config.HTTPCookieStorage = nil;
        config.URLCache = nil;
        _session = [NSURLSession sessionWithConfiguration:config delegate:nil
                                            delegateQueue:NSOperationQueue.mainQueue];
    }
    return self;
}

- (void)invalidate
{
    _cached = nil;
    [_task cancel];
    _task = nil;
    _pending = nil;
}

- (void)fetch:(void (^)(PulsePublicIPResult *))completion
{
    if (_cached && NSProcessInfo.processInfo.systemUptime - _fetchedAt < kCacheSeconds) {
        completion(_cached);
        return;
    }
    _pending = [completion copy];
    if (_task)
        return;
    __weak PulsePublicIP *weakSelf = self;
    NSURL *url = [NSURL URLWithString:whoami_url()];
    _task = [_session dataTaskWithURL:url completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        PulsePublicIP *strongSelf = weakSelf;
        if (!strongSelf || error.code == NSURLErrorCancelled)
            return;
        strongSelf->_task = nil;
        PulsePublicIPResult *result = nil;
        NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse *)response).statusCode : 0;
        id json = !error && status == 200 && data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
        if ([json isKindOfClass:NSDictionary.class] && json_string(json, @"ip")) {
            result = [[PulsePublicIPResult alloc] init];
            result.ip = json_string(json, @"ip");
            // { ip, geo: { countryCode, city, asName, ... } | null }
            id geo = json[@"geo"];
            if ([geo isKindOfClass:NSDictionary.class]) {
                result.country = json_string(geo, @"countryCode");
                result.city = json_string(geo, @"city");
                result.isp = json_string(geo, @"asName");
            }
            strongSelf->_cached = result;
            strongSelf->_fetchedAt = NSProcessInfo.processInfo.systemUptime;
        }
        void (^pending)(PulsePublicIPResult *) = strongSelf->_pending;
        strongSelf->_pending = nil;
        if (pending)
            pending(result);
    }];
    [_task resume];
}

@end
