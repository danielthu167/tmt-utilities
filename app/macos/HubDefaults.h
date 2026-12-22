// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

#include "hub_defaults.h"

/* Loads the bundled defaults file (AppDefaults.plist) over the catalog's built-in values. */

/* Fills out from a plist dictionary. Entries naming an unknown app, or with the wrong type, are
 * skipped; everything not mentioned keeps the built-in value. Returns the number of entries
 * that were skipped. */
NSUInteger HubDefaultsApply(NSDictionary *plist, HubDefaults *out);

/* Built-in values, then the bundle's AppDefaults.plist on top when it is present and valid. */
void HubDefaultsLoad(NSBundle *bundle, HubDefaults *out);

/* The main bundle's defaults, loaded once per process. Never NULL. */
const HubDefaults *HubDefaultsShared(void);
