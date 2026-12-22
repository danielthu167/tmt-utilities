// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef HUB_MIGRATE_H
#define HUB_MIGRATE_H

/* What each module app takes over from the old all-in-one TMT Utilities on first launch.
 * The one place that says which settings keys and data folders belong to which app.
 * Platform-neutral: the app layer does the copying. */

#include <stddef.h>

/* Set in the module app's own settings once its migration ran. */
#define HUB_MIGRATE_MARKER "migrate.allInOne.done"

/* Settings domain of the all-in-one: "com.tmt.utilities" (beta: "com.tmt.utilities.beta"). */
const char *hub_legacy_domain(int beta);

/* 1 when key of the legacy domain belongs to app app_id ("pulse", "clip", …), else 0. */
int hub_migrate_owns_key(const char *app_id, const char *key);

/* Application Support subfolders the app owns ("Pulse", "Clip"); NULL past the end or for an
 * unknown app. */
const char *hub_migrate_dir_at(const char *app_id, size_t index);

/* 1 when the Hub's Reset to Defaults keeps this settings key: the migration marker (so the old
 * all-in-one settings are not copied back) and user data stored in settings (Term macros and
 * command history); 0 for every other key and for NULL. */
int hub_reset_keeps_key(const char *key);

/* The same question for a value of an app's Windows settings key
 * (HKCU\Software\TMT\<App>): 1 for every key hub_reset_keeps_key keeps and for user data kept
 * there (Break's "Stats": its statistics, which Reset to Defaults keeps on every OS; Term's
 * "Macro<digits>": its serial macros, the Windows form of term.macros); 0 for
 * every other value, an unknown app and NULL. app_id is the catalog id ("break"); the Hub
 * itself ("hub") keeps nothing. */
int hub_reset_keeps_windows_value(const char *app_id, const char *name);

#endif
