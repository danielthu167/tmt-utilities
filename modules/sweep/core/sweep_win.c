// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_win.h"

#include <stddef.h>
#include <string.h>

/* The matcher is local on purpose: sweep_match.h needs a reverse-DNS bundle id and matches by
 * name only for the Library root. Path safety is its own rule too (see the header). */

static int fold(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int is_sep(int c)
{
    return c == '\\' || c == '/';
}

static int is_name_sep(int c)
{
    return c == ' ' || c == '.' || c == '-' || c == '_';
}

/* Compares the first n bytes of a and b ignoring ASCII case (UTF-8 bytes >= 0x80 exactly). */
static int equal_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (fold((unsigned char)a[i]) != fold((unsigned char)b[i]))
            return 0;
    return 1;
}

/* Like equal_n, with '/' and '\' equal. */
static int path_equal_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (is_sep((unsigned char)a[i]) && is_sep((unsigned char)b[i]))
            continue;
        if (fold((unsigned char)a[i]) != fold((unsigned char)b[i]))
            return 0;
    }
    return 1;
}

int sweep_win_name_is_usable(const char *name)
{
    size_t n, i;
    if (!name)
        return 0;
    n = strlen(name);
    if (n < SWEEP_WIN_MIN_NAME)
        return 0;
    for (i = 0; i < n; i++)
        if (!is_sep((unsigned char)name[i]) && !is_name_sep((unsigned char)name[i]))
            return 1;
    return 0;
}

/* entry equals base, or starts with base followed by a separator. */
static int matches_base(const char *base, size_t base_len, const char *entry, size_t entry_len)
{
    if (entry_len < base_len || !equal_n(base, entry, base_len))
        return 0;
    return entry_len == base_len || is_name_sep((unsigned char)entry[base_len]);
}

int sweep_win_is_leftover(const char *app_name, const char *publisher, const char *entry_name)
{
    size_t app_len, entry_len;
    if (!sweep_win_name_is_usable(app_name) || !entry_name)
        return 0;
    app_len = strlen(app_name);
    entry_len = strlen(entry_name);
    if (matches_base(app_name, app_len, entry_name, entry_len))
        return 1;
    if (sweep_win_name_is_usable(publisher)) {
        size_t pub_len = strlen(publisher);
        if (entry_len > pub_len + 1 && matches_base(publisher, pub_len, entry_name, pub_len) &&
            is_name_sep((unsigned char)entry_name[pub_len]) &&
            matches_base(app_name, app_len, entry_name + pub_len + 1, entry_len - pub_len - 1))
            return 1;
    }
    return 0;
}

static int entry_is_plain(const char *entry)
{
    size_t i, n;
    if (!entry || !*entry)
        return 0;
    if (strcmp(entry, ".") == 0 || strcmp(entry, "..") == 0)
        return 0;
    n = strlen(entry);
    for (i = 0; i < n; i++)
        if (is_sep((unsigned char)entry[i]) || entry[i] == ':')
            return 0;
    return 1;
}

/* True when `path` (after the drive) is `prefix` or lies below it. */
static int under_prefix(const char *path, const char *prefix)
{
    size_t n = strlen(prefix);
    if (strlen(path) < n || !path_equal_n(path, prefix, n))
        return 0;
    return path[n] == '\0' || is_sep((unsigned char)path[n]);
}

static int is_protected(const char *after_drive)
{
    static const char *const prefixes[] = {
        "\\Windows", "\\Program Files", "\\Program Files (x86)",
        "\\ProgramData\\Microsoft", "\\ProgramData\\Packages",
    };
    size_t i;
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++)
        if (under_prefix(after_drive, prefixes[i]))
            return 1;
    return 0;
}

int sweep_win_path_is_under(const char *path, const char *dir)
{
    size_t n;
    if (!path || !dir || !*path || !*dir)
        return 0;
    n = strlen(dir);
    while (n > 0 && is_sep((unsigned char)dir[n - 1]))
        n--;
    if (n == 0 || strlen(path) < n || !path_equal_n(path, dir, n))
        return 0;
    return path[n] == '\0' || is_sep((unsigned char)path[n]);
}

int sweep_win_leftover_is_offered(const char *entry_path, int holds_programs, const char *chosen_exe)
{
    if (!entry_path || !*entry_path)
        return 0;
    if (!holds_programs)
        return 1;
    return sweep_win_path_is_under(chosen_exe, entry_path);
}

int sweep_win_entry_is_removable(const char *root_path, const char *entry_name, int is_symlink,
                                 const char *app_name, const char *publisher)
{
    char root[1024];
    char full[1100];
    size_t n, tail, i;
    int known = 0;

    if (is_symlink || !entry_is_plain(entry_name) || !root_path)
        return 0;
    n = strlen(root_path);
    while (n > 0 && is_sep((unsigned char)root_path[n - 1]))
        n--;
    if (n < 4 || n >= sizeof(root))
        return 0;
    memcpy(root, root_path, n);
    root[n] = '\0';
    /* Drive prefix "X:" and a separator. */
    if (!((root[0] >= 'A' && root[0] <= 'Z') || (root[0] >= 'a' && root[0] <= 'z')) || root[1] != ':' ||
        !is_sep((unsigned char)root[2]))
        return 0;

    /* Exactly one known scan root at the end. */
    tail = strlen("\\ProgramData");
    if (n - 2 == tail && path_equal_n(root + 2, "\\ProgramData", tail)) {
        known = 1;
    } else {
        static const char *const app_data[] = { "\\AppData\\Roaming", "\\AppData\\Local" };
        for (i = 0; i < 2 && !known; i++) {
            tail = strlen(app_data[i]);
            /* A user folder (at least one component) must come before \AppData. */
            if (n - 2 > tail + 1 && path_equal_n(root + n - tail, app_data[i], tail))
                known = 1;
        }
    }
    if (!known)
        return 0;

    if (is_protected(root + 2))
        return 0;
    if ((strlen(entry_name) == 9 && equal_n(entry_name, "Microsoft", 9)) ||
        (strlen(entry_name) == 7 && equal_n(entry_name, "Windows", 7)))
        return 0;
    /* root + "\\" + entry must also stay clear of the protected list. */
    if (n + 1 + strlen(entry_name) >= sizeof(full))
        return 0;
    memcpy(full, root, n);
    full[n] = '\\';
    strcpy(full + n + 1, entry_name);
    if (is_protected(full + 2))
        return 0;
    return sweep_win_is_leftover(app_name, publisher, entry_name);
}

/* ---- Installed programs, nested leftovers, registry and uninstall commands ---- */

#define MAX_NAME 512
#define MAX_COMPONENTS 32

typedef struct {
    const char *s;
    size_t n;
} Slice;

static int slice_is(Slice a, const char *literal)
{
    size_t n = strlen(literal);
    return a.n == n && equal_n(a.s, literal, n);
}

static int slice_in(Slice a, const char *const *list, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++)
        if (slice_is(a, list[i]))
            return 1;
    return 0;
}

/* a equals base, or starts with base followed by a name separator. */
static int slice_has_base(Slice a, const char *base)
{
    return matches_base(base, strlen(base), a.s, a.n);
}

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))

/* Names in a scan root that no program may claim: Windows' own folders and keys. */
static const char *const kReserved[] = {
    "Packages", "Temp", "Programs", "Package Cache", "Application Data", "Desktop", "Documents",
    "Start Menu", "Templates", "History", "Temporary Internet Files", "Favorites", "USOShared",
    "USOPrivate", "SoftwareDistribution", "ssh", "Comms", "ConnectedDevicesPlatform", "CrashDumps",
    "D3DSCache", "IsolatedStorage", "PeerDistRepub", "PlaceholderTileLogoFolder", "Publishers",
    "VirtualStore", "regid.1991-06.com.microsoft", "Common Files", "Diagnostics", "ElevatedDiagnostics",
    /* Start Menu groups that belong to Windows. */
    "Startup", "Administrative Tools", "Accessories", "Accessibility", "System Tools", "Maintenance",
    "desktop.ini",
    /* HKCU\Software keys that belong to Windows. */
    "Classes", "Policies", "Wow6432Node", "RegisteredApplications", "Clients", "ODBC",
};

/* Vendor folders and keys shared by several programs: never removed as a whole. */
static const char *const kSharedVendors[] = {
    "Adobe", "Apple", "Apple Computer", "Google", "JetBrains", "Mozilla", "Intel", "NVIDIA",
    "NVIDIA Corporation", "AMD", "Oracle", "Autodesk", "Amazon", "Valve", "Sun", "Java",
};

/* The TMT apps' own data: "TMT", "TMT <more>" and the com.tmt.utilities id family. */
static int slice_is_tmt(Slice a)
{
    static const char family[] = "com.tmt.utilities";
    if (slice_has_base(a, "TMT"))
        return 1;
    return a.n >= sizeof(family) - 1 && equal_n(a.s, family, sizeof(family) - 1);
}

static int slice_is_reserved(Slice a)
{
    return slice_has_base(a, "Microsoft") || slice_has_base(a, "Windows") || slice_is_tmt(a) ||
           slice_in(a, kReserved, COUNT(kReserved));
}

static Slice slice_of(const char *text)
{
    Slice a;
    a.s = text;
    a.n = strlen(text);
    return a;
}

int sweep_win_match_is_default_checked(SweepWinMatch match)
{
    return match == SWEEP_WIN_MATCH_EXACT;
}

int sweep_win_names_equal(const char *a, const char *b)
{
    size_t n;
    if (!a || !b)
        return 0;
    n = strlen(a);
    return strlen(b) == n && equal_n(a, b, n);
}

static size_t copy_out(const char *text, size_t n, char *out, size_t capacity)
{
    if (!out || capacity == 0)
        return 0;
    if (n >= capacity) {
        out[0] = '\0';
        return 0;
    }
    memcpy(out, text, n);
    out[n] = '\0';
    return n;
}

static int is_digit(int c)
{
    return c >= '0' && c <= '9';
}

/* "1.2", "v3.0.1", "24.08": digits and dots with at least one dot, optional leading v. */
static int token_is_version(const char *t, size_t n)
{
    size_t i = 0, dots = 0;
    if (n > 1 && (t[0] == 'v' || t[0] == 'V'))
        i = 1;
    if (i >= n || !is_digit((unsigned char)t[i]))
        return 0;
    for (; i < n; i++) {
        if (t[i] == '.')
            dots++;
        else if (!is_digit((unsigned char)t[i]))
            return 0;
    }
    return dots > 0;
}

static int token_in(const char *t, size_t n, const char *const *list, size_t count)
{
    Slice a;
    a.s = t;
    a.n = n;
    return slice_in(a, list, count);
}

/* Length of `text` (n bytes) without trailing spaces and the given trailing characters. */
static size_t trim_tail(const char *text, size_t n, const char *extra)
{
    while (n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\t' || strchr(extra, text[n - 1]) != NULL))
        n--;
    return n;
}

/* "en-US", "pt_BR": a language and a region. */
static int token_is_locale(const char *t, size_t n)
{
    return n == 5 && t[0] >= 'a' && t[0] <= 'z' && t[1] >= 'a' && t[1] <= 'z' && (t[2] == '-' || t[2] == '_') &&
           t[3] >= 'A' && t[3] <= 'Z' && t[4] >= 'A' && t[4] <= 'Z';
}

/* Length of `display` (n bytes) without its trailing version, architecture and bracket
 * decorations, and without a trailing locale when `strip_locale` is set. */
static size_t clean_length(const char *display, size_t n, int strip_locale)
{
    static const char *const decorations[] = { "x64", "x86", "64-bit", "32-bit", "64bit", "32bit",
                                               "version", "ver", "ver.", "v" };
    size_t start;

    for (;;) {
        size_t before = n, i;
        n = trim_tail(display, n, "-_,");
        if (n > 0 && (display[n - 1] == ')' || display[n - 1] == ']')) {
            char open = display[n - 1] == ')' ? '(' : '[';
            for (i = n - 1; i > 0 && display[i] != open; i--)
                ;
            if (i > 0)
                n = i;   /* cut the whole group; a name that starts with one is left alone */
        } else if (n > 0) {
            for (start = n; start > 0 && display[start - 1] != ' '; start--)
                ;
            if (start > 0 && (token_is_version(display + start, n - start) ||
                              token_in(display + start, n - start, decorations, COUNT(decorations)) ||
                              (strip_locale && token_is_locale(display + start, n - start))))
                n = start;
        }
        if (n == before)
            break;
    }
    return n;
}

size_t sweep_win_clean_name(const char *display, char *out, size_t capacity)
{
    size_t n, full;
    char probe[MAX_NAME];

    if (out && capacity > 0)
        out[0] = '\0';
    if (!display)
        return 0;
    while (*display == ' ' || *display == '\t')
        display++;
    full = trim_tail(display, strlen(display), "");
    n = clean_length(display, full, 0);
    if (n < sizeof(probe)) {
        memcpy(probe, display, n);
        probe[n] = '\0';
        if (!sweep_win_name_is_usable(probe))
            n = full;
    } else {
        n = full;
    }
    return copy_out(display, n, out, capacity);
}

size_t sweep_win_clean_publisher(const char *publisher, char *out, size_t capacity)
{
    static const char *const suffixes[] = { "Inc", "Inc.", "LLC", "L.L.C.", "Ltd", "Ltd.", "Limited",
                                            "Corporation", "Corp", "Corp.", "Co", "Co.", "GmbH", "AG",
                                            "S.A.", "SAS", "B.V.", "Pty", "PLC", "s.r.o.", "Incorporated" };
    size_t n, full, start;

    if (out && capacity > 0)
        out[0] = '\0';
    if (!publisher)
        return 0;
    while (*publisher == ' ' || *publisher == '\t')
        publisher++;
    full = trim_tail(publisher, strlen(publisher), "");
    n = full;
    for (;;) {
        size_t before = n;
        n = trim_tail(publisher, n, ",");
        for (start = n; start > 0 && publisher[start - 1] != ' '; start--)
            ;
        if (start > 0 && token_in(publisher + start, n - start, suffixes, COUNT(suffixes)))
            n = start;
        if (n == before)
            break;
    }
    if (n == 0)
        n = full;
    return copy_out(publisher, n, out, capacity);
}

int sweep_win_alt_name_is_usable(const char *name)
{
    static const char *const generic[] = {
        "app", "application", "bin", "setup", "install", "installer", "uninstall", "uninstaller",
        "unins000", "launcher", "update", "updater", "client", "main", "program", "current",
        "x64", "x86", "win32", "win64", "release", "debug", "portable", "tools", "tool", "data",
        "new folder", "downloads", "desktop", "documents", "start", "run", "game", "games",
    };
    Slice a;
    if (!sweep_win_name_is_usable(name))
        return 0;
    a = slice_of(name);
    if (slice_in(a, generic, COUNT(generic)) || slice_is_reserved(a) ||
        slice_in(a, kSharedVendors, COUNT(kSharedVendors)))
        return 0;
    return !token_is_version(name, a.n);
}

/* EXACT / PREFIX / NONE of `entry` against one name. */
static SweepWinMatch match_name(const char *name, size_t name_len, const char *entry, size_t entry_len)
{
    if (!matches_base(name, name_len, entry, entry_len))
        return SWEEP_WIN_MATCH_NONE;
    return entry_len == name_len ? SWEEP_WIN_MATCH_EXACT : SWEEP_WIN_MATCH_PREFIX;
}

/* Bytes of the leading "<publisher><sep>" of `name`, or 0. */
static size_t publisher_prefix(const char *publisher, const char *name, size_t name_len)
{
    size_t pub_len;
    if (!sweep_win_name_is_usable(publisher))
        return 0;
    pub_len = strlen(publisher);
    if (name_len > pub_len + 1 && equal_n(publisher, name, pub_len) && is_name_sep((unsigned char)name[pub_len]))
        return pub_len + 1;
    return 0;
}

SweepWinMatch sweep_win_classify(const char *app_name, const char *publisher, const char *entry_name)
{
    Slice entry;
    SweepWinMatch match;
    size_t skip;

    if (!sweep_win_name_is_usable(app_name) || !entry_is_plain(entry_name))
        return SWEEP_WIN_MATCH_NONE;
    entry = slice_of(entry_name);
    if (slice_is_reserved(entry) || slice_in(entry, kSharedVendors, COUNT(kSharedVendors)))
        return SWEEP_WIN_MATCH_NONE;
    match = match_name(app_name, strlen(app_name), entry.s, entry.n);
    if (match != SWEEP_WIN_MATCH_NONE)
        return match;
    skip = publisher_prefix(publisher, entry.s, entry.n);
    if (skip > 0)
        return match_name(app_name, strlen(app_name), entry.s + skip, entry.n - skip);
    return SWEEP_WIN_MATCH_NONE;
}

int sweep_win_name_is_shared_tool(const char *entry_name)
{
    static const char *const tools[] = {
        "Python", "pip", "Java", "nodejs", "npm", "npm-cache", "Ruby", "Go", "Rust", "cargo", "Git",
        "NuGet", "Composer", "Conda", "Anaconda", "Anaconda3", "Android", "Docker", "Unity", "Perl",
        "PHP", "R", "Julia", "Arduino", "Arduino15", "VirtualBox", "VMware",
    };
    return entry_name && slice_in(slice_of(entry_name), tools, COUNT(tools));
}

int sweep_win_is_vendor_dir(const char *publisher, const char *entry_name)
{
    if (!sweep_win_name_is_usable(publisher) || !entry_is_plain(entry_name))
        return 0;
    if (slice_is_reserved(slice_of(entry_name)))
        return 0;
    return sweep_win_names_equal(publisher, entry_name);
}

SweepWinMatch sweep_win_classify_in_vendor(const char *app_name, const char *publisher, const char *entry_name)
{
    Slice entry;
    SweepWinMatch match;
    size_t app_len, skip;

    if (!sweep_win_name_is_usable(app_name) || !entry_is_plain(entry_name))
        return SWEEP_WIN_MATCH_NONE;
    entry = slice_of(entry_name);
    if (slice_is_reserved(entry))
        return SWEEP_WIN_MATCH_NONE;
    app_len = strlen(app_name);
    match = match_name(app_name, app_len, entry.s, entry.n);
    if (match != SWEEP_WIN_MATCH_NONE)
        return match;
    skip = publisher_prefix(publisher, app_name, app_len);
    if (skip > 0 && sweep_win_name_is_usable(app_name + skip))
        return match_name(app_name + skip, app_len - skip, entry.s, entry.n);
    return SWEEP_WIN_MATCH_NONE;
}

SweepWinMatch sweep_win_classify_shortcut(const char *app_name, const char *publisher, const char *file_name)
{
    char stem[MAX_NAME];
    size_t n;

    if (!file_name)
        return SWEEP_WIN_MATCH_NONE;
    n = strlen(file_name);
    if (n <= 4 || n >= sizeof(stem) || (!equal_n(file_name + n - 4, ".lnk", 4) && !equal_n(file_name + n - 4, ".url", 4)))
        return SWEEP_WIN_MATCH_NONE;
    memcpy(stem, file_name, n - 4);
    stem[n - 4] = '\0';
    return sweep_win_classify(app_name, publisher, stem);
}

int sweep_win_entry_is_claimed_by(const char *entry_name, const char *app_name, const char *publisher,
                                  const char *other_name)
{
    size_t app_len, other_len, entry_len, skip;

    if (!entry_name || !app_name || !other_name || !*other_name)
        return 0;
    app_len = strlen(app_name);
    other_len = strlen(other_name);
    entry_len = strlen(entry_name);
    skip = publisher_prefix(publisher, app_name, app_len);
    app_name += skip;
    app_len -= skip;
    skip = publisher_prefix(publisher, other_name, other_len);
    other_name += skip;
    other_len -= skip;
    skip = publisher_prefix(publisher, entry_name, entry_len);
    entry_name += skip;
    entry_len -= skip;
    if (app_len == 0 || other_len <= app_len || !matches_base(app_name, app_len, other_name, other_len))
        return 0;   /* the other program's name does not extend this one's */
    return matches_base(other_name, other_len, entry_name, entry_len);
}

int sweep_win_app_is_protected(const char *app_name, const char *publisher)
{
    static const char *const components[] = {
        "Windows", "Microsoft Windows", "Microsoft Edge", "Microsoft Visual C++", "Microsoft .NET",
        "Microsoft ASP.NET", "Microsoft Update", "Microsoft Windows Desktop Runtime",
    };
    char clean[MAX_NAME];
    Slice name;
    size_t i;

    if (!sweep_win_name_is_usable(app_name))
        return 1;
    name = slice_of(app_name);
    if (equal_n(app_name, "TMT", 3) || slice_is_tmt(name))
        return 1;
    if (publisher && sweep_win_clean_publisher(publisher, clean, sizeof(clean)) > 0 &&
        sweep_win_names_equal(clean, "TMT Electronic"))
        return 1;
    for (i = 0; i < COUNT(components); i++)
        if (slice_has_base(name, components[i]))
            return 1;
    return 0;
}

/* One path component that names exactly one file system entry: no "." or "..", no character
 * Windows reserves or expands, no trailing dot or space (Windows drops them), no 8.3 short name. */
static int component_is_plain(Slice c)
{
    size_t i;
    if (c.n == 0 || (c.n == 1 && c.s[0] == '.') || (c.n == 2 && c.s[0] == '.' && c.s[1] == '.'))
        return 0;
    if (c.s[c.n - 1] == '.' || c.s[c.n - 1] == ' ')
        return 0;
    for (i = 0; i < c.n; i++) {
        unsigned char ch = (unsigned char)c.s[i];
        if (ch < 0x20 || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|')
            return 0;
        if (ch == '~' && i + 1 < c.n && is_digit((unsigned char)c.s[i + 1]))
            return 0;
    }
    return 1;
}

/* Splits "X:\a\b" into plain components; -1 when it is not such a path. */
static int split_drive_path(const char *path, Slice *comps, int max)
{
    const char *p;
    int count = 0;

    if (!path || strlen(path) >= 1024)
        return -1;
    if (!((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) || path[1] != ':' ||
        !is_sep((unsigned char)path[2]))
        return -1;
    p = path + 3;
    if (!*p)
        return 0;
    for (;;) {
        Slice c;
        c.s = p;
        while (*p && !is_sep((unsigned char)*p))
            p++;
        c.n = (size_t)(p - c.s);
        if (!component_is_plain(c) || count >= max)
            return -1;
        comps[count++] = c;
        if (!*p)
            break;
        p++;
    }
    return count;
}

static int is_app_data_kind(Slice c)
{
    return slice_is(c, "Roaming") || slice_is(c, "Local") || slice_is(c, "LocalLow");
}

int sweep_win_path_is_removable(const char *path, int is_reparse)
{
    Slice comps[MAX_COMPONENTS];
    int count, base = -1, i, rest, may_be_start_menu = 0;

    if (is_reparse)
        return 0;
    count = split_drive_path(path, comps, MAX_COMPONENTS);
    if (count < 2)
        return 0;
    if (slice_is(comps[0], "Windows") || slice_is(comps[0], "Program Files") ||
        slice_is(comps[0], "Program Files (x86)"))
        return 0;
    if (slice_is(comps[0], "ProgramData")) {
        base = 1;
        may_be_start_menu = 1;
    } else {
        /* A profile folder (at least one component) comes before \AppData\<kind>. */
        for (i = 1; i + 1 < count; i++) {
            if (slice_is(comps[i], "AppData") && is_app_data_kind(comps[i + 1])) {
                base = i + 2;
                may_be_start_menu = slice_is(comps[i + 1], "Roaming");
                break;
            }
        }
    }
    if (base < 0)
        return 0;
    if (may_be_start_menu && count - base > 4 && slice_is(comps[base], "Microsoft") &&
        slice_is(comps[base + 1], "Windows") && slice_is(comps[base + 2], "Start Menu") &&
        slice_is(comps[base + 3], "Programs"))
        base += 4;
    rest = count - base;
    if (rest < 1 || rest > 2)
        return 0;
    if (slice_is_reserved(comps[base]))
        return 0;
    if (rest == 1 && slice_in(comps[base], kSharedVendors, COUNT(kSharedVendors)))
        return 0;
    if (rest == 2 && slice_is_tmt(comps[base + 1]))
        return 0;
    return 1;
}

int sweep_win_app_folder_is_removable(const char *path)
{
    static const char *const top_reserved[] = {
        "Windows", "ProgramData", "System Volume Information", "$Recycle.Bin", "Recovery", "PerfLogs",
        "Documents and Settings", "MSOCache", "Boot", "EFI", "Config.Msi", "inetpub", "$WinREAgent",
        "Windows.old", "WindowsApps", "OneDriveTemp", "$SysReset", "$Windows.~BT", "$Windows.~WS",
    };
    static const char *const program_files_shared[] = {
        "Common Files", "WindowsApps", "ModifiableWindowsApps", "Internet Explorer",
        "Uninstall Information", "Reference Assemblies", "MSBuild", "dotnet",
    };
    Slice comps[MAX_COMPONENTS];
    int count, i;

    count = split_drive_path(path, comps, MAX_COMPONENTS);
    if (count < 1)
        return 0;
    /* The folder and its parent: a TMT app's folder, or one inside "TMT". */
    for (i = count > 2 ? count - 2 : 0; i < count; i++)
        if (slice_is_tmt(comps[i]))
            return 0;
    if (slice_in(comps[0], top_reserved, COUNT(top_reserved)))
        return 0;
    if (slice_is(comps[0], "Program Files") || slice_is(comps[0], "Program Files (x86)")) {
        if (count < 2)
            return 0;
        return !slice_in(comps[1], program_files_shared, COUNT(program_files_shared)) &&
               !slice_has_base(comps[1], "Microsoft") && !slice_has_base(comps[1], "Windows");
    }
    if (slice_is(comps[0], "Users")) {
        if (count < 4)
            return 0;   /* \Users, a profile, or a folder directly in it (Desktop, Documents, ...) */
        if (slice_is(comps[2], "AppData")) {
            if (count < 5 || !is_app_data_kind(comps[3]) || slice_has_base(comps[4], "Microsoft") ||
                slice_has_base(comps[4], "Windows"))
                return 0;
            if (slice_is(comps[4], "Programs"))
                return count >= 6 && !slice_is_reserved(comps[5]);
            return !slice_is_reserved(comps[4]);
        }
    }
    return 1;
}

int sweep_win_regkey_is_removable(const char *subkey)
{
    Slice comps[4];
    const char *p = subkey;
    int count = 0;

    if (!subkey || strlen(subkey) >= 512)
        return 0;
    for (;;) {
        Slice c;
        c.s = p;
        while (*p && *p != '\\')
            p++;
        c.n = (size_t)(p - c.s);
        if (c.n == 0 || count >= 4 || memchr(c.s, '/', c.n) != NULL || memchr(c.s, '*', c.n) != NULL ||
            memchr(c.s, '?', c.n) != NULL)
            return 0;
        comps[count++] = c;
        if (!*p)
            break;
        p++;
    }
    if (count < 2 || count > 3 || !slice_is(comps[0], "Software"))
        return 0;
    if (slice_is_reserved(comps[1]))
        return 0;
    if (count == 2 && slice_in(comps[1], kSharedVendors, COUNT(kSharedVendors)))
        return 0;
    if (count == 3 && slice_is_tmt(comps[2]))
        return 0;
    return 1;
}

static int is_hex(int c)
{
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int sweep_win_is_guid(const char *text)
{
    size_t i;
    if (!text || strlen(text) != 38 || text[0] != '{' || text[37] != '}')
        return 0;
    for (i = 1; i < 37; i++) {
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (text[i] != '-')
                return 0;
        } else if (!is_hex((unsigned char)text[i])) {
            return 0;
        }
    }
    return 1;
}

int sweep_win_split_command(const char *command, size_t *exe_start, size_t *exe_length)
{
    size_t start = 0, i, n;

    if (!command || !exe_start || !exe_length)
        return 0;
    while (command[start] == ' ' || command[start] == '\t')
        start++;
    n = strlen(command);
    if (command[start] == '"') {
        start++;
        for (i = start; i < n && command[i] != '"'; i++)
            ;
        if (i >= n || i == start)
            return 0;   /* no closing quote, or "" */
        *exe_start = start;
        *exe_length = i - start;
        return 1;
    }
    for (i = start; i + 4 <= n; i++) {
        if (equal_n(command + i, ".exe", 4) && (i + 4 == n || command[i + 4] == ' ' || command[i + 4] == '\t')) {
            *exe_start = start;
            *exe_length = i + 4 - start;
            return i > start;
        }
    }
    for (i = start; i < n && command[i] != ' ' && command[i] != '\t'; i++)
        ;
    *exe_start = start;
    *exe_length = i - start;
    return i > start;
}

int sweep_win_command_is_under(const char *command, const char *dir)
{
    char exe[1024];
    size_t start, length, n;

    if (!dir || !sweep_win_split_command(command, &start, &length) || length >= sizeof(exe))
        return 0;
    memcpy(exe, command + start, length);
    exe[length] = '\0';
    n = strlen(dir);
    while (n > 0 && is_sep((unsigned char)dir[n - 1]))
        n--;
    return length > n + 1 && sweep_win_path_is_under(exe, dir);
}

/* ---- Rules that keep a row unticked, or keep it off the list ---- */

int sweep_win_row_is_default_checked(SweepWinMatch match, int has_note, int installed, int picked)
{
    return match == SWEEP_WIN_MATCH_EXACT && !has_note && !installed && !picked;
}

static int slice_is_usable(Slice a)
{
    size_t i;
    if (a.n < SWEEP_WIN_MIN_NAME)
        return 0;
    for (i = 0; i < a.n; i++)
        if (!is_sep((unsigned char)a.s[i]) && !is_name_sep((unsigned char)a.s[i]))
            return 1;
    return 0;
}

#define MAX_FORMS 3

/* The forms a program name is compared in: without decorations, and also without a leading
 * "<publisher><sep>" of either program. `buffer` holds the text the slices point into. */
static int name_forms(const char *name, const char *publisher_a, const char *publisher_b, char *buffer,
                      Slice *forms)
{
    const char *publishers[2];
    size_t n, skip;
    int count = 0, i;

    if (!name)
        return 0;
    while (*name == ' ' || *name == '\t')
        name++;
    n = clean_length(name, trim_tail(name, strlen(name), ""), 1);
    if (n == 0 || n >= MAX_NAME)
        return 0;
    memcpy(buffer, name, n);
    buffer[n] = '\0';
    forms[0].s = buffer;
    forms[0].n = n;
    if (!slice_is_usable(forms[0]))
        return 0;
    count = 1;
    publishers[0] = publisher_a;
    publishers[1] = publisher_b;
    for (i = 0; i < 2; i++) {
        skip = publisher_prefix(publishers[i], buffer, n);
        if (skip > 0) {
            Slice form;
            form.s = buffer + skip;
            form.n = n - skip;
            if (slice_is_usable(form))
                forms[count++] = form;
        }
    }
    return count;
}

SweepWinNameRelation sweep_win_name_relation(const char *name, const char *publisher, const char *other_name,
                                             const char *other_publisher)
{
    char pub_a[MAX_NAME], pub_b[MAX_NAME], text_a[MAX_NAME], text_b[MAX_NAME];
    Slice forms_a[MAX_FORMS], forms_b[MAX_FORMS];
    int count_a, count_b, i, j, extends = 0;

    sweep_win_clean_publisher(publisher, pub_a, sizeof(pub_a));
    sweep_win_clean_publisher(other_publisher, pub_b, sizeof(pub_b));
    count_a = name_forms(name, pub_a, pub_b, text_a, forms_a);
    count_b = name_forms(other_name, pub_a, pub_b, text_b, forms_b);
    for (i = 0; i < count_a; i++) {
        for (j = 0; j < count_b; j++) {
            Slice a = forms_a[i], b = forms_b[j];
            if (!matches_base(a.s, a.n, b.s, b.n))
                continue;
            if (a.n == b.n)
                return SWEEP_WIN_NAME_SAME;
            extends = 1;
        }
    }
    return extends ? SWEEP_WIN_NAME_EXTENDS : SWEEP_WIN_NAME_UNRELATED;
}

int sweep_win_path_is_tmt(const char *path)
{
    const char *p = path;
    if (!path)
        return 0;
    while (*p) {
        Slice c;
        c.s = p;
        while (*p && !is_sep((unsigned char)*p))
            p++;
        c.n = (size_t)(p - c.s);
        if (c.n > 0 && slice_is_tmt(c))
            return 1;
        if (*p)
            p++;
    }
    return 0;
}

int sweep_win_dir_is_named_after(const char *dir, const char *app_name, const char *publisher)
{
    Slice comps[MAX_COMPONENTS];
    char leaf[MAX_NAME];
    int count;

    if (!sweep_win_app_folder_is_removable(dir))
        return 0;
    count = split_drive_path(dir, comps, MAX_COMPONENTS);
    if (count < 1 || comps[count - 1].n >= sizeof(leaf))
        return 0;
    memcpy(leaf, comps[count - 1].s, comps[count - 1].n);
    leaf[comps[count - 1].n] = '\0';
    return sweep_win_classify(app_name, publisher, leaf) == SWEEP_WIN_MATCH_EXACT;
}

int sweep_win_target_is_programs(const char *target, const char *named_dir, const char *own_exe)
{
    if (!target || !*target || sweep_win_path_is_tmt(target))
        return 0;
    if (own_exe && *own_exe && sweep_win_path_is_under(target, own_exe) && sweep_win_path_is_under(own_exe, target))
        return 1;
    if (named_dir && *named_dir) {
        size_t n = strlen(named_dir);
        while (n > 0 && is_sep((unsigned char)named_dir[n - 1]))
            n--;
        return strlen(target) > n + 1 && sweep_win_path_is_under(target, named_dir);
    }
    return 0;
}

int sweep_win_run_entry_is_programs(const char *value_name, const char *command, const char *named_dir,
                                    const char *own_exe)
{
    char exe[1024];
    size_t start, length;

    if (!value_name || !*value_name || slice_is_tmt(slice_of(value_name)))
        return 0;
    if (!sweep_win_split_command(command, &start, &length) || length >= sizeof(exe))
        return 0;
    memcpy(exe, command + start, length);
    exe[length] = '\0';
    return sweep_win_target_is_programs(exe, named_dir, own_exe);
}

int sweep_win_folder_is_user_folder(const char *path, const char *const *known, size_t count)
{
    size_t i;
    if (!path || !*path || !known)
        return 0;
    for (i = 0; i < count; i++)
        if (known[i] && *known[i] && sweep_win_path_is_under(known[i], path))
            return 1;
    return 0;
}

int sweep_win_row_conflicts_with_install(const char *row_path, const char *install_dir)
{
    if (!row_path || !*row_path || !install_dir || !*install_dir)
        return 0;
    if (sweep_win_path_is_under(install_dir, row_path))
        return 1;   /* the row holds that program */
    return sweep_win_app_folder_is_removable(install_dir) && sweep_win_path_is_under(row_path, install_dir);
}

/* ---- Starting an uninstaller: an allowlist ---- */

int sweep_win_uninstaller_path_is_allowed(const char *path)
{
    /* Programs that run what their arguments name: never an uninstaller of their own. */
    static const char *const hosts[] = {
        "cmd", "powershell", "powershell_ise", "pwsh", "wscript", "cscript", "mshta", "bash", "sh", "wsl",
        "conhost", "wt", "rundll32", "regsvr32", "msiexec", "reg", "regedit", "regedt32", "schtasks", "sc",
        "net", "net1", "forfiles", "pcalua", "explorer", "control", "wmic", "certutil", "bitsadmin", "curl",
        "ftp", "tftp", "ssh", "scp", "msbuild", "installutil", "regasm", "regsvcs", "odbcconf", "hh", "at",
        "scriptrunner", "python", "pythonw", "py", "pyw", "node", "java", "javaw", "perl", "ruby", "php",
        "dllhost", "mmc", "cmstp", "ie4uinit", "presentationhost", "msdt", "winget", "start", "runas",
        "taskkill", "robocopy", "xcopy", "takeown", "icacls", "attrib", "format", "diskpart", "bcdedit",
    };
    const char *p, *leaf;
    Slice stem;
    size_t n;

    if (!path)
        return 0;
    n = strlen(path);
    if (n < 8 || n >= 1024)   /* "X:\a.exe" at least */
        return 0;
    if (!((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) || path[1] != ':' ||
        path[2] != '\\')
        return 0;
    p = path + 3;
    leaf = p;
    for (;;) {
        Slice c;
        size_t i;
        c.s = p;
        while (*p && *p != '\\')
            p++;
        c.n = (size_t)(p - c.s);
        if (c.n == 0 || (c.n == 1 && c.s[0] == '.') || (c.n == 2 && c.s[0] == '.' && c.s[1] == '.'))
            return 0;
        if (c.s[c.n - 1] == '.' || c.s[c.n - 1] == ' ')
            return 0;
        for (i = 0; i < c.n; i++) {
            unsigned char ch = (unsigned char)c.s[i];
            if (ch < 0x20 || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' ||
                ch == '>' || ch == '|')
                return 0;
        }
        leaf = c.s;
        if (!*p)
            break;
        p++;
    }
    stem.s = leaf;
    stem.n = strlen(leaf);
    if (stem.n <= 4 || !equal_n(stem.s + stem.n - 4, ".exe", 4))
        return 0;
    stem.n -= 4;
    if (stem.s[stem.n - 1] == '.' || stem.s[stem.n - 1] == ' ')
        return 0;
    return !slice_in(stem, hosts, COUNT(hosts));
}

static int is_blank(int c)
{
    return c == ' ' || c == '\t';
}

int sweep_win_command_candidate(const char *command, size_t index, size_t *exe_start, size_t *exe_length,
                                size_t *args_start)
{
    size_t start = 0, i, n, seen = 0;

    if (!command || !exe_start || !exe_length || !args_start)
        return 0;
    while (is_blank((unsigned char)command[start]))
        start++;
    n = strlen(command);
    if (command[start] == '"') {
        start++;
        for (i = start; i < n && command[i] != '"'; i++)
            ;
        /* One candidate: the quoted text, closed, and followed by a blank or the end. */
        if (index != 0 || i >= n || i == start || (i + 1 < n && !is_blank((unsigned char)command[i + 1])))
            return 0;
        *exe_start = start;
        *exe_length = i - start;
        for (i++; i < n && is_blank((unsigned char)command[i]); i++)
            ;
        *args_start = i;
        return 1;
    }
    for (i = start; i + 4 <= n; i++) {
        if (!equal_n(command + i, ".exe", 4) || i == start || (i + 4 < n && !is_blank((unsigned char)command[i + 4])))
            continue;
        if (seen++ < index)
            continue;
        *exe_start = start;
        *exe_length = i + 4 - start;
        for (i += 4; i < n && is_blank((unsigned char)command[i]); i++)
            ;
        *args_start = i;
        return 1;
    }
    return 0;
}

int sweep_win_command_pick(const int *usable, int count)
{
    int i, found = -1;
    if (!usable)
        return -1;
    for (i = 0; i < count; i++) {
        if (!usable[i])
            continue;
        if (found >= 0)
            return -1;   /* two files could be meant: not ours to choose */
        found = i;
    }
    return found;
}

int sweep_win_path_is_drive_path(const char *path)
{
    if (!path)
        return 0;
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' &&
           path[2] == '\\' && path[3] != '\0' && !is_sep((unsigned char)path[3]);
}

/* ---- Registry export ---- */

int sweep_win_reg_sz_is_plain(const unsigned char *data, size_t size)
{
    size_t i;
    if (!data || size < 2 || size % 2 != 0)
        return 0;
    if (data[size - 2] != 0 || data[size - 1] != 0)
        return 0;   /* not terminated: only the bytes say what it holds */
    for (i = 0; i + 2 < size; i += 2) {
        unsigned unit = (unsigned)data[i] | ((unsigned)data[i + 1] << 8);
        if (unit < 0x20)
            return 0;   /* an embedded NUL or a control character */
    }
    return 1;
}
