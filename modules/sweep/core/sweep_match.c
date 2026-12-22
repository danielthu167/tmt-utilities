// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_match.h"

#include <stddef.h>
#include <string.h>

static const char *const kRootDirs[SWEEP_ROOT_COUNT] = {
    "Application Support", "Caches", "Logs", "HTTPStorages", "WebKit", "Containers",
    "Preferences", "Saved Application State", "Cookies", "LaunchAgents", "Group Containers",
    "Application Scripts", "",
};

/* Folders directly in ~/Library that a same-name app must never claim: the
 * ones macOS and Apple apps create, plus vendor folders shared by many apps. */
static const char *const kLibraryReserved[] = {
    "Accessibility", "Accounts", "Assistant", "Assistants", "Audio", "Autosave Information", "Biome",
    "Calendars", "CallServices", "CloudStorage", "ColorPickers", "Colors", "ColorSync", "Compositions",
    "Contacts", "ContainerManager", "Cookies", "CoreFollowUp", "Daemon Containers", "Dictionaries",
    "DoNotDisturb", "DuetExpertCenter", "Developer", "Favorites", "Finance", "FontCollections", "Fonts",
    "Frameworks", "FrontBoard", "GameKit", "HomeKit", "IdentityServices", "Input Methods",
    "Internet Plug-Ins", "Intents", "Keyboard", "Keyboard Layouts", "KeyboardServices", "Keychains",
    "LanguageModeling", "LockdownMode", "Mail", "Maps", "Messages", "Metadata", "Mobile Documents",
    "Music", "News", "Notes", "Passes", "PersonalizationPortrait", "Photos", "PreferencePanes",
    "Printers", "PrivateCloudCompute", "QuickLook", "Reminders", "Safari", "SafariSafeBrowsing",
    "Screen Savers", "Scripts", "Services", "Sharing", "Shortcuts", "Sounds", "Spelling", "Spotlight",
    "Staging", "StatusKit", "Stickers", "Suggestions", "SyncedPreferences", "Translation", "Trial",
    "Weather", "Workflows",
    /* Vendor folders shared by several apps. */
    "Adobe", "Apple", "Google", "JetBrains", "Microsoft", "Mozilla",
};

const char *sweep_root_dir(SweepRoot root)
{
    return ((int)root >= 0 && (int)root < SWEEP_ROOT_COUNT) ? kRootDirs[root] : NULL;
}

int sweep_root_needs_consent(SweepRoot root)
{
    return root == SWEEP_ROOT_CONTAINERS || root == SWEEP_ROOT_GROUP_CONTAINERS;
}

static int is_sep(char c)
{
    return c == '/' || c == '\\';
}

static int is_label_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

int sweep_bundle_id_is_valid(const char *bundle_id)
{
    size_t labels = 0, len = 0;
    const char *p;

    if (!bundle_id || !*bundle_id)
        return 0;
    for (p = bundle_id;; p++) {
        if (*p == '.' || *p == '\0') {
            if (len == 0)
                return 0;
            labels++;
            len = 0;
            if (*p == '\0')
                break;
        } else if (is_label_char(*p)) {
            len++;
        } else {
            return 0;
        }
    }
    return labels >= 3;
}

/* 1 when entry is one plain name: non-empty, no separator, not "." or "..". */
static int entry_is_plain(const char *entry)
{
    const char *p;

    if (!entry || !*entry || strcmp(entry, ".") == 0 || strcmp(entry, "..") == 0)
        return 0;
    for (p = entry; *p; p++) {
        if (is_sep(*p))
            return 0;
    }
    return 1;
}

/* entry == id + suffix. */
static int equals_id_suffix(const char *entry, const char *id, const char *suffix)
{
    size_t n = strlen(id);
    return strncmp(entry, id, n) == 0 && strcmp(entry + n, suffix) == 0;
}

/* entry == id + "." + at least one more char (and, when tail is set, ends with
 * tail after at least one char). */
static int has_id_prefix(const char *entry, const char *id, const char *tail)
{
    size_t n = strlen(id), e = strlen(entry), t = tail ? strlen(tail) : 0;

    if (strncmp(entry, id, n) != 0 || entry[n] != '.' || e <= n + 1)
        return 0;
    if (!tail)
        return 1;
    return e > n + 1 + t && strcmp(entry + e - t, tail) == 0;
}

/* rest == id, or rest starts with id + "." + more. */
static int is_id_or_child(const char *rest, const char *id)
{
    return strcmp(rest, id) == 0 || has_id_prefix(rest, id, NULL);
}

static int is_team_id(const char *s, size_t n)
{
    size_t i;

    if (n != 10)
        return 0;
    for (i = 0; i < n; i++) {
        if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9')))
            return 0;
    }
    return 1;
}

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static int equals_ignore_case(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        if (ascii_lower((unsigned char)*a) != ascii_lower((unsigned char)*b))
            return 0;
    }
    return *a == *b;
}

static int root_allows_name(SweepRoot root)
{
    switch (root) {
    case SWEEP_ROOT_APP_SUPPORT:
    case SWEEP_ROOT_CACHES:
    case SWEEP_ROOT_LOGS:
    case SWEEP_ROOT_HTTP_STORAGES:
    case SWEEP_ROOT_WEBKIT:
    case SWEEP_ROOT_CONTAINERS:
    case SWEEP_ROOT_LIBRARY:
        return 1;
    default:
        return 0;
    }
}

/* Directory-style roots where <id>.<more> siblings (helpers, agents, extensions) live. */
static int root_allows_prefix(SweepRoot root)
{
    switch (root) {
    case SWEEP_ROOT_APP_SUPPORT:
    case SWEEP_ROOT_CACHES:
    case SWEEP_ROOT_LOGS:
    case SWEEP_ROOT_HTTP_STORAGES:
    case SWEEP_ROOT_WEBKIT:
    case SWEEP_ROOT_CONTAINERS:
    case SWEEP_ROOT_APP_SCRIPTS:
        return 1;
    default:
        return 0;
    }
}

/* 1 when entry names a Library folder a same-name app must not claim. */
static int library_reserved(const char *entry)
{
    size_t i;

    for (i = 0; i < sizeof(kRootDirs) / sizeof(kRootDirs[0]); i++) {
        if (kRootDirs[i][0] && equals_ignore_case(entry, kRootDirs[i]))
            return 1;
    }
    for (i = 0; i < sizeof(kLibraryReserved) / sizeof(kLibraryReserved[0]); i++) {
        if (equals_ignore_case(entry, kLibraryReserved[i]))
            return 1;
    }
    return 0;
}

/* <TEAMID>.<id>[.*]: team-prefixed app group / extension scripts. */
static int is_team_prefixed(const char *entry, const char *bundle_id)
{
    const char *dot = strchr(entry, '.');
    return dot && is_team_id(entry, (size_t)(dot - entry)) && is_id_or_child(dot + 1, bundle_id);
}

SweepMatch sweep_classify(SweepRoot root, const char *entry, const char *bundle_id, const char *app_name)
{
    if ((int)root < 0 || (int)root >= SWEEP_ROOT_COUNT || !entry_is_plain(entry) ||
        !sweep_bundle_id_is_valid(bundle_id))
        return SWEEP_MATCH_NONE;

    switch (root) {
    case SWEEP_ROOT_PREFERENCES:
        return equals_id_suffix(entry, bundle_id, ".plist") ? SWEEP_MATCH_EXACT : SWEEP_MATCH_NONE;
    case SWEEP_ROOT_SAVED_STATE:
        return equals_id_suffix(entry, bundle_id, ".savedState") ? SWEEP_MATCH_EXACT : SWEEP_MATCH_NONE;
    case SWEEP_ROOT_COOKIES:
        return equals_id_suffix(entry, bundle_id, ".binarycookies") ? SWEEP_MATCH_EXACT : SWEEP_MATCH_NONE;
    case SWEEP_ROOT_LAUNCH_AGENTS:
        if (equals_id_suffix(entry, bundle_id, ".plist"))
            return SWEEP_MATCH_EXACT;
        return has_id_prefix(entry, bundle_id, ".plist") ? SWEEP_MATCH_PREFIX : SWEEP_MATCH_NONE;
    case SWEEP_ROOT_GROUP_CONTAINERS:
        if (strncmp(entry, "group.", 6) == 0 && is_id_or_child(entry + 6, bundle_id))
            return SWEEP_MATCH_GROUP;
        return is_team_prefixed(entry, bundle_id) ? SWEEP_MATCH_GROUP : SWEEP_MATCH_NONE;
    case SWEEP_ROOT_LIBRARY:
        /* Only a same-name folder, never one of Library's own folders. */
        if (app_name && strlen(app_name) >= 3 && equals_ignore_case(entry, app_name) && !library_reserved(entry))
            return SWEEP_MATCH_NAME;
        return SWEEP_MATCH_NONE;
    case SWEEP_ROOT_HTTP_STORAGES:
        if (equals_id_suffix(entry, bundle_id, ".binarycookies"))
            return SWEEP_MATCH_EXACT;
        break;
    case SWEEP_ROOT_APP_SCRIPTS:
        if (is_team_prefixed(entry, bundle_id))
            return SWEEP_MATCH_GROUP;
        break;
    default:
        break;
    }

    /* Directory-style roots. */
    if (strcmp(entry, bundle_id) == 0)
        return SWEEP_MATCH_EXACT;
    if (root_allows_prefix(root) && has_id_prefix(entry, bundle_id, NULL))
        return SWEEP_MATCH_PREFIX;
    if (app_name && root_allows_name(root) && strlen(app_name) >= 3 && equals_ignore_case(entry, app_name))
        return SWEEP_MATCH_NAME;
    return SWEEP_MATCH_NONE;
}

int sweep_entry_is_claimed_by(SweepRoot root, const char *entry, const char *bundle_id, const char *other_id)
{
    size_t n;

    if (!entry || !bundle_id || !other_id)
        return 0;
    n = strlen(bundle_id);
    if (strncmp(other_id, bundle_id, n) != 0 || other_id[n] != '.' || other_id[n + 1] == '\0')
        return 0;
    return sweep_classify(root, entry, other_id, NULL) != SWEEP_MATCH_NONE;
}

int sweep_match_is_default_checked(SweepMatch match)
{
    return match == SWEEP_MATCH_EXACT || match == SWEEP_MATCH_GROUP;
}

int sweep_app_is_protected(const char *bundle_id, const char *app_path, const char *self_id)
{
    if (!sweep_bundle_id_is_valid(bundle_id) || !app_path)
        return 1;
    if (strncmp(bundle_id, "com.apple.", 10) == 0 || strncmp(app_path, "/System/", 8) == 0)
        return 1;
    if (self_id && *self_id) {
        size_t s = strlen(self_id), b = strlen(bundle_id);
        if (strcmp(bundle_id, self_id) == 0)
            return 1;
        if (equals_id_suffix(bundle_id, self_id, ".beta"))
            return 1; /* running prod, target is beta */
        if (s > 5 && strcmp(self_id + s - 5, ".beta") == 0 && b == s - 5 && strncmp(bundle_id, self_id, b) == 0)
            return 1; /* running beta, target is prod */
    }
    return 0;
}

/* Number of components of an absolute path ("/..." or "X:\..."); -1 when it
 * is not absolute or has an empty, "." or ".." component. */
static int path_components(const char *root_path)
{
    const char *p = root_path;
    int components = 0;

    if (!root_path)
        return -1;
    if (is_sep(p[0]))
        p += 1;
    else if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && is_sep(p[2]))
        p += 3;
    else
        return -1;

    for (;;) {
        const char *start = p;
        size_t n;
        while (*p && !is_sep(*p))
            p++;
        n = (size_t)(p - start);
        if (n == 0)
            return -1; /* "//", trailing separator, or bare "/" */
        if ((n == 1 && start[0] == '.') || (n == 2 && start[0] == '.' && start[1] == '.'))
            return -1;
        components++;
        if (!*p)
            break;
        p++;
    }
    return components;
}

int sweep_root_path_is_safe(const char *root_path)
{
    return path_components(root_path) >= 3;
}

int sweep_path_is_entry_of(const char *path, const char *dir)
{
    size_t n;

    if (!path || !dir || path_components(dir) < 1)
        return 0;
    n = strlen(dir);
    return strncmp(path, dir, n) == 0 && is_sep(path[n]) && entry_is_plain(path + n + 1);
}

int sweep_item_is_removable(const char *root_path, const char *entry, int is_symlink, SweepMatch match)
{
    return !is_symlink && match != SWEEP_MATCH_NONE && entry_is_plain(entry) && sweep_root_path_is_safe(root_path);
}

static int id_is_foreign_owned(const char *id)
{
    return is_id_or_child(id, "com.apple") || is_id_or_child(id, "com.tmt.utilities");
}

/* One "group." / "groups." / "<TEAMID>." prefix off an app-group id; NULL when there is none. */
static const char *group_strip_prefix(const char *id)
{
    const char *dot = strchr(id, '.');
    if (strncmp(id, "group.", 6) == 0)
        return id + 6;
    if (strncmp(id, "groups.", 7) == 0)
        return id + 7;
    if (dot && is_team_id(id, (size_t)(dot - id)))
        return dot + 1;
    return NULL;
}

int sweep_group_id_is_accepted(const char *group_id)
{
    const char *rest, *next;

    if (!group_id || !entry_is_plain(group_id))
        return 0;
    /* Every stripped form is checked: group.<TEAMID>.com.apple.x is Apple's too. */
    for (rest = group_id;; rest = next) {
        if (id_is_foreign_owned(rest))
            return 0;
        next = group_strip_prefix(rest);
        if (!next)
            break;
    }
    return sweep_bundle_id_is_valid(rest);
}

int sweep_embedded_id_is_accepted(const char *embedded_id, const char *const *others, unsigned count)
{
    unsigned i;

    if (!sweep_bundle_id_is_valid(embedded_id) || id_is_foreign_owned(embedded_id))
        return 0;
    /* Both directions: an id under another app's id, or one another app's id sits under. */
    for (i = 0; others && i < count; i++) {
        if (others[i] && *others[i] && (is_id_or_child(embedded_id, others[i]) || is_id_or_child(others[i], embedded_id)))
            return 0;
    }
    return 1;
}

int sweep_group_is_shared(const char *group_id, const char *const *others, unsigned count)
{
    unsigned i;

    if (!group_id || !others)
        return 0;
    for (i = 0; i < count; i++) {
        if (others[i] && strcmp(others[i], group_id) == 0)
            return 1;
    }
    return 0;
}

SweepMatch sweep_classify_group(SweepRoot root, const char *entry, const char *group_id)
{
    if (root != SWEEP_ROOT_GROUP_CONTAINERS && root != SWEEP_ROOT_APP_SCRIPTS)
        return SWEEP_MATCH_NONE;
    if (!entry || !sweep_group_id_is_accepted(group_id) || strcmp(entry, group_id) != 0)
        return SWEEP_MATCH_NONE;
    return SWEEP_MATCH_GROUP;
}

SweepMatch sweep_classify_embedded(SweepRoot root, const char *entry, const char *embedded_id)
{
    SweepMatch match;

    if (!sweep_bundle_id_is_valid(embedded_id) || id_is_foreign_owned(embedded_id))
        return SWEEP_MATCH_NONE;
    /* EXACT only: group folders come from the declared app groups, never from an id's shape. */
    match = sweep_classify(root, entry, embedded_id, NULL);
    return match == SWEEP_MATCH_EXACT ? match : SWEEP_MATCH_NONE;
}

static int match_rank(SweepMatch m)
{
    switch (m) {
    case SWEEP_MATCH_EXACT:
    case SWEEP_MATCH_GROUP:
        return 3;
    case SWEEP_MATCH_PREFIX:
        return 2;
    case SWEEP_MATCH_NAME:
        return 1;
    default:
        return 0;
    }
}

SweepMatch sweep_match_stronger(SweepMatch a, SweepMatch b)
{
    return match_rank(b) > match_rank(a) ? b : a;
}
