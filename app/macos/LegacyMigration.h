// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// First launch of a module app: copies the settings keys and Application Support folders it
/// owns (hub_migrate.h) from the old all-in-one TMT Utilities into its own bundle-id domain and
/// folder. Runs once (marker key), never overwrites a value the app already has and never
/// touches the source. A failed folder copy leaves the marker unset so the next launch retries.
@interface TMTLegacyMigration : NSObject

/// Call before anything registers or reads defaults. appId: the product id (TMT_PRODUCT_ID).
+ (void)runForAppId:(NSString *)appId defaults:(NSUserDefaults *)defaults;

@end

NS_ASSUME_NONNULL_END
