// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "sweep_win.h"
#include "test_util.h"

#include <string.h>

#define PD "C:\\ProgramData"
#define LOCAL "C:\\Users\\alice\\AppData\\Local"
#define ROAM "C:\\Users\\alice\\AppData\\Roaming"

int main(void)
{
    /* Usable names. */
    CHECK(sweep_win_name_is_usable("Foo") == 1);
    CHECK(sweep_win_name_is_usable("go") == 0);
    CHECK(sweep_win_name_is_usable("") == 0);
    CHECK(sweep_win_name_is_usable(NULL) == 0);
    CHECK(sweep_win_name_is_usable("...") == 0);

    /* Exact, case-insensitive, prefix with separator; never substring. */
    CHECK(sweep_win_is_leftover("Foo", NULL, "Foo") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "FOO") == 1);
    CHECK(sweep_win_is_leftover("foo", NULL, "Foo") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "Foo Cache") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "foo.helper") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "Foo-updater") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "Foo_data") == 1);
    CHECK(sweep_win_is_leftover("Foo", NULL, "Foobar") == 0);
    CHECK(sweep_win_is_leftover("Foo", NULL, "MyFoo") == 0);
    CHECK(sweep_win_is_leftover("Foo", NULL, "xFoo Cache") == 0);
    CHECK(sweep_win_is_leftover("Foo", NULL, "Fo") == 0);
    CHECK(sweep_win_is_leftover("Foo", NULL, NULL) == 0);

    /* Short names match nothing. */
    CHECK(sweep_win_is_leftover("go", NULL, "go") == 0);
    CHECK(sweep_win_is_leftover("go", NULL, "go.exe") == 0);
    CHECK(sweep_win_is_leftover(NULL, NULL, "Foo") == 0);

    /* Publisher form only as "<publisher><sep><app>"; the publisher alone is not a leftover. */
    CHECK(sweep_win_is_leftover("Foo", "Acme", "Acme Foo") == 1);
    CHECK(sweep_win_is_leftover("Foo", "Acme", "acme-foo") == 1);
    CHECK(sweep_win_is_leftover("Foo", "Acme", "Acme") == 0);
    CHECK(sweep_win_is_leftover("Foo", "Acme", "Acme Bar") == 0);
    CHECK(sweep_win_is_leftover("Foo", "Acme", "AcmeFoo") == 0);

    /* Removable under the known roots. */
    CHECK(sweep_win_entry_is_removable(PD, "Foo", 0, "Foo", NULL) == 1);
    CHECK(sweep_win_entry_is_removable(PD "\\", "Foo", 0, "Foo", NULL) == 1);
    CHECK(sweep_win_entry_is_removable("c:\\programdata", "foo", 0, "Foo", NULL) == 1);
    CHECK(sweep_win_entry_is_removable(LOCAL, "Foo", 0, "Foo", NULL) == 1);
    CHECK(sweep_win_entry_is_removable(ROAM, "Foo Cache", 0, "Foo", NULL) == 1);
    CHECK(sweep_win_entry_is_removable(LOCAL, "Acme Foo", 0, "Foo", "Acme") == 1);

    /* Entry must be one plain component. */
    CHECK(sweep_win_entry_is_removable(PD, "..", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, ".", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, "Foo\\bar", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, "Foo/bar", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, "Foo:x", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, "", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, NULL, 0, "Foo", NULL) == 0);

    /* Reparse points are refused. */
    CHECK(sweep_win_entry_is_removable(PD, "Foo", 1, "Foo", NULL) == 0);

    /* Protected locations and names. */
    CHECK(sweep_win_entry_is_removable(PD, "Microsoft", 0, "Microsoft", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(LOCAL, "Windows", 0, "Windows", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD "\\Microsoft", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\Windows", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\Program Files", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\Program Files (x86)", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\Windows" "\\ProgramData", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD "\\Packages", "Foo", 0, "Foo", NULL) == 0);

    /* Not a known scan root. */
    CHECK(sweep_win_entry_is_removable("C:\\Users\\alice", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\Users\\alice\\Documents", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("C:\\AppData\\Local", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("\\ProgramData", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable("D:\\stuff\\ProgramData", "Foo", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(NULL, "Foo", 0, "Foo", NULL) == 0);

    /* The scan root itself is never offered. */
    CHECK(sweep_win_entry_is_removable(PD, "", 0, "ProgramData", NULL) == 0);

    /* Name must match. */
    CHECK(sweep_win_entry_is_removable(PD, "Foobar", 0, "Foo", NULL) == 0);
    CHECK(sweep_win_entry_is_removable(PD, "go", 0, "go", NULL) == 0);

    /* Containment: case and separators do not matter, a shared prefix is not enough. */
    CHECK(sweep_win_path_is_under("C:\\Users\\a\\AppData\\Local\\Slack\\app-4.0\\slack.exe",
                                  "c:/users/a/appdata/local/slack") == 1);
    CHECK(sweep_win_path_is_under("C:\\Apps\\Foo", "C:\\Apps\\Foo\\") == 1);
    CHECK(sweep_win_path_is_under("C:\\Apps\\Foo2\\foo.exe", "C:\\Apps\\Foo") == 0);
    CHECK(sweep_win_path_is_under("C:\\Apps", "C:\\Apps\\Foo") == 0);
    CHECK(sweep_win_path_is_under("C:\\Apps\\Foo", "\\") == 0);
    CHECK(sweep_win_path_is_under(NULL, "C:\\Apps") == 0);
    CHECK(sweep_win_path_is_under("C:\\Apps", "") == 0);

    /* An install folder in %LOCALAPPDATA% is offered only for the app that lives in it. */
    {
        const char *discord = "C:\\Users\\a\\AppData\\Local\\Discord";
        const char *discord_exe = "C:\\Users\\a\\AppData\\Local\\Discord\\app-1.0.9\\Discord.exe";
        const char *other_exe = "C:\\Users\\a\\AppData\\Local\\Discord PTB\\app-1.0\\DiscordPTB.exe";
        CHECK(sweep_win_leftover_is_offered(discord, 1, discord_exe) == 1);
        CHECK(sweep_win_leftover_is_offered(discord, 1, other_exe) == 0);
        CHECK(sweep_win_leftover_is_offered(discord, 1, "D:\\Tools\\Discord.exe") == 0);
        CHECK(sweep_win_leftover_is_offered(discord, 1, NULL) == 0);
        /* A data folder (no programs inside) stays a leftover. */
        CHECK(sweep_win_leftover_is_offered("C:\\Users\\a\\AppData\\Roaming\\discord", 0, discord_exe) == 1);
        CHECK(sweep_win_leftover_is_offered("", 0, discord_exe) == 0);
    }
    /* ---- Display names and publishers ---- */
    {
        char out[64];
        CHECK(sweep_win_clean_name("Foo 1.2.3 (64-bit)", out, sizeof(out)) == 3 && strcmp(out, "Foo") == 0);
        CHECK(sweep_win_clean_name("7-Zip 24.08 (x64)", out, sizeof(out)) > 0 && strcmp(out, "7-Zip") == 0);
        CHECK(sweep_win_clean_name("Foo version 2.1", out, sizeof(out)) > 0 && strcmp(out, "Foo") == 0);
        CHECK(sweep_win_clean_name("Foo Editor v3.0 - x64", out, sizeof(out)) > 0 && strcmp(out, "Foo Editor") == 0);
        CHECK(sweep_win_clean_name("  Foo  ", out, sizeof(out)) > 0 && strcmp(out, "Foo") == 0);
        /* A bare number is part of the name; a name that would become unusable is kept. */
        CHECK(sweep_win_clean_name("Foo 2", out, sizeof(out)) > 0 && strcmp(out, "Foo 2") == 0);
        CHECK(sweep_win_clean_name("Go 1.22", out, sizeof(out)) > 0 && strcmp(out, "Go 1.22") == 0);
        CHECK(sweep_win_clean_name("(Foo)", out, sizeof(out)) > 0 && strcmp(out, "(Foo)") == 0);
        CHECK(sweep_win_clean_name(NULL, out, sizeof(out)) == 0 && out[0] == '\0');
        CHECK(sweep_win_clean_name("Foo Bar", out, 4) == 0 && out[0] == '\0');

        CHECK(sweep_win_clean_publisher("Acme, Inc.", out, sizeof(out)) > 0 && strcmp(out, "Acme") == 0);
        CHECK(sweep_win_clean_publisher("Acme LLC", out, sizeof(out)) > 0 && strcmp(out, "Acme") == 0);
        CHECK(sweep_win_clean_publisher("Acme Software Co., Ltd.", out, sizeof(out)) > 0 &&
              strcmp(out, "Acme Software") == 0);
        CHECK(sweep_win_clean_publisher("Acme", out, sizeof(out)) > 0 && strcmp(out, "Acme") == 0);
        CHECK(sweep_win_clean_publisher("Inc", out, sizeof(out)) > 0 && strcmp(out, "Inc") == 0);
    }
    CHECK(sweep_win_alt_name_is_usable("FooEdit") == 1);
    CHECK(sweep_win_alt_name_is_usable("bin") == 0);
    CHECK(sweep_win_alt_name_is_usable("Uninstall") == 0);
    CHECK(sweep_win_alt_name_is_usable("unins000") == 0);
    CHECK(sweep_win_alt_name_is_usable("1.2.3") == 0);
    CHECK(sweep_win_alt_name_is_usable("Microsoft") == 0);
    CHECK(sweep_win_alt_name_is_usable("Google") == 0);
    CHECK(sweep_win_alt_name_is_usable("go") == 0);
    CHECK(sweep_win_names_equal("Foo", "FOO") == 1);
    CHECK(sweep_win_names_equal("Foo", "Foo ") == 0);
    CHECK(sweep_win_names_equal(NULL, "Foo") == 0);

    /* ---- Classification: exact is ticked, prefix is not ---- */
    CHECK(sweep_win_classify("Foo", NULL, "foo") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify("Foo", NULL, "Foo Cache") == SWEEP_WIN_MATCH_PREFIX);
    CHECK(sweep_win_classify("Foo", NULL, "Foobar") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Foo", "Acme", "Acme Foo") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify("Foo", "Acme", "Acme-Foo-Updater") == SWEEP_WIN_MATCH_PREFIX);
    CHECK(sweep_win_classify("Foo", "Acme", "Acme") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("go", NULL, "go") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Foo", NULL, "Foo\\x") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_match_is_default_checked(SWEEP_WIN_MATCH_EXACT) == 1);
    CHECK(sweep_win_match_is_default_checked(SWEEP_WIN_MATCH_PREFIX) == 0);
    CHECK(sweep_win_match_is_default_checked(SWEEP_WIN_MATCH_NONE) == 0);
    /* Reserved names and shared vendor folders are never a program's, whatever it is called. */
    CHECK(sweep_win_classify("Microsoft", NULL, "Microsoft") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Microsoft Office", NULL, "Microsoft Office") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Windows", NULL, "Windows Kits") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Temp", NULL, "Temp") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Programs", NULL, "Programs") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Packages", NULL, "Packages") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Google", NULL, "Google") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Startup", NULL, "Startup") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("Classes", NULL, "Classes") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("TMT", NULL, "TMT") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("TMT Clip", NULL, "TMT Clip") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify("com.tmt.utilities", NULL, "com.tmt.utilities.clip") == SWEEP_WIN_MATCH_NONE);

    /* Folders a runtime shares between its versions are never ticked for the user. */
    CHECK(sweep_win_name_is_shared_tool("Python") == 1);
    CHECK(sweep_win_name_is_shared_tool("npm") == 1);
    CHECK(sweep_win_name_is_shared_tool("docker") == 1);
    CHECK(sweep_win_name_is_shared_tool("Python Tools") == 0);
    CHECK(sweep_win_name_is_shared_tool("Foo") == 0);
    CHECK(sweep_win_name_is_shared_tool(NULL) == 0);

    /* The publisher's folder is looked into, never removed. */
    CHECK(sweep_win_is_vendor_dir("Acme", "acme") == 1);
    CHECK(sweep_win_is_vendor_dir("Google", "Google") == 1);
    CHECK(sweep_win_is_vendor_dir("Acme", "Acme Foo") == 0);
    CHECK(sweep_win_is_vendor_dir("Microsoft", "Microsoft") == 0);
    CHECK(sweep_win_is_vendor_dir("TMT", "TMT") == 0);
    CHECK(sweep_win_is_vendor_dir(NULL, "Acme") == 0);
    CHECK(sweep_win_classify_in_vendor("Foo", "Acme", "Foo") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify_in_vendor("Foo", "Acme", "Foo Beta") == SWEEP_WIN_MATCH_PREFIX);
    CHECK(sweep_win_classify_in_vendor("Google Chrome", "Google", "Chrome") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify_in_vendor("Google Chrome", "Google", "Chrome SxS") == SWEEP_WIN_MATCH_PREFIX);
    CHECK(sweep_win_classify_in_vendor("Google Chrome", "Google", "Drive") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify_in_vendor("Acme Go", "Acme", "Go") == SWEEP_WIN_MATCH_NONE);   /* too short */
    CHECK(sweep_win_classify_in_vendor("Foo", "Acme", "Windows") == SWEEP_WIN_MATCH_NONE);

    /* Start Menu shortcuts. */
    CHECK(sweep_win_classify_shortcut("Foo", NULL, "Foo.lnk") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, "Foo Help.LNK") == SWEEP_WIN_MATCH_PREFIX);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, "Foo.url") == SWEEP_WIN_MATCH_EXACT);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, "Foo.exe") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, "Foobar.lnk") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, ".lnk") == SWEEP_WIN_MATCH_NONE);
    CHECK(sweep_win_classify_shortcut("Foo", NULL, NULL) == SWEEP_WIN_MATCH_NONE);

    /* Data of another installed program whose name extends this one's is not listed. */
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, "Foo Reader") == 1);
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader Cache", "Foo", NULL, "Foo Reader") == 1);
    CHECK(sweep_win_entry_is_claimed_by("foo-reader", "Foo", NULL, "Foo-Reader") == 1);
    CHECK(sweep_win_entry_is_claimed_by("Foo Cache", "Foo", NULL, "Foo Reader") == 0);
    CHECK(sweep_win_entry_is_claimed_by("Foo", "Foo", NULL, "Foo Reader") == 0);
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, "Foo") == 0);         /* the program itself */
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, "Bar Reader") == 0);  /* unrelated */
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, "Foobar") == 0);      /* not an extension */
    CHECK(sweep_win_entry_is_claimed_by("Acme Foo Reader", "Foo", "Acme", "Acme Foo Reader") == 1);
    CHECK(sweep_win_entry_is_claimed_by("Chrome Beta", "Google Chrome", "Google", "Google Chrome Beta") == 1);
    CHECK(sweep_win_entry_is_claimed_by("Chrome", "Google Chrome", "Google", "Google Chrome Beta") == 0);
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, NULL) == 0);
    CHECK(sweep_win_entry_is_claimed_by("Foo Reader", "Foo", NULL, "") == 0);

    /* Programs that are never offered. */
    CHECK(sweep_win_app_is_protected("Foo", "Acme") == 0);
    CHECK(sweep_win_app_is_protected("Microsoft Office", "Microsoft Corporation") == 0);
    CHECK(sweep_win_app_is_protected("go", NULL) == 1);
    CHECK(sweep_win_app_is_protected(NULL, NULL) == 1);
    CHECK(sweep_win_app_is_protected("TMT Clip", NULL) == 1);
    CHECK(sweep_win_app_is_protected("tmt sweep beta", NULL) == 1);
    CHECK(sweep_win_app_is_protected("Foo", "TMT Electronic") == 1);
    CHECK(sweep_win_app_is_protected("Foo", "TMT Electronic Co., Ltd.") == 1);
    CHECK(sweep_win_app_is_protected("Windows Driver Package", NULL) == 1);
    CHECK(sweep_win_app_is_protected("Microsoft Edge WebView2 Runtime", NULL) == 1);
    CHECK(sweep_win_app_is_protected("Microsoft Visual C++ 2015-2022 Redistributable (x64)", NULL) == 1);
    CHECK(sweep_win_app_is_protected("Microsoft .NET Runtime", NULL) == 1);

    /* ---- Final path gate ---- */
    CHECK(sweep_win_path_is_removable(PD "\\Foo", 0) == 1);
    CHECK(sweep_win_path_is_removable(PD "\\Acme\\Foo", 0) == 1);
    CHECK(sweep_win_path_is_removable(ROAM "\\Foo", 0) == 1);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Acme\\Foo", 0) == 1);
    CHECK(sweep_win_path_is_removable("C:\\Users\\alice\\AppData\\LocalLow\\Foo", 0) == 1);
    CHECK(sweep_win_path_is_removable("c:/users/alice/appdata/local/foo", 0) == 1);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Google\\Chrome", 0) == 1);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\Foo.lnk", 0) == 1);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\Acme\\Foo.lnk", 0) == 1);
    CHECK(sweep_win_path_is_removable(PD "\\Microsoft\\Windows\\Start Menu\\Programs\\Foo", 0) == 1);
    /* Reparse points, the roots themselves, anything deeper. */
    CHECK(sweep_win_path_is_removable(PD "\\Foo", 1) == 0);
    CHECK(sweep_win_path_is_removable(PD, 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM, 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Users\\alice\\AppData", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Acme\\Foo\\bar", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\A\\B\\C.lnk", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Microsoft\\Windows\\Start Menu\\Programs\\Foo.lnk", 0) == 0);
    /* Reserved names, Windows' own folders, shared vendor folders as a whole, the TMT apps. */
    CHECK(sweep_win_path_is_removable(PD "\\Microsoft", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Microsoft\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Microsoft Help", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Packages\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Temp", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Programs\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable(LOCAL "\\Google", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\TMT", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\TMT Clip", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Acme\\TMT Clip", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\com.tmt.utilities.clip", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\Startup", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\Startup\\Foo.lnk", 0) == 0);
    CHECK(sweep_win_path_is_removable(ROAM "\\Microsoft\\Windows\\Start Menu\\Programs\\Windows PowerShell", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Windows\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Windows\\System32\\config\\systemprofile\\AppData\\Local\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Program Files\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Program Files (x86)\\AppData\\Local\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\Users\\alice\\Documents\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("C:\\AppData\\Local\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("D:\\stuff\\ProgramData\\Foo", 0) == 0);
    /* Not one plain entry: relative parts, wildcards, short names, trailing dots and spaces. */
    CHECK(sweep_win_path_is_removable(PD "\\Foo\\..", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\..\\Windows", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Foo\\", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\*", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Foo?", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\MICROS~1", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Microsoft.", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Microsoft ", 0) == 0);
    CHECK(sweep_win_path_is_removable(PD "\\Foo:stream", 0) == 0);
    CHECK(sweep_win_path_is_removable("\\ProgramData\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("\\\\server\\share\\ProgramData\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable("ProgramData\\Foo", 0) == 0);
    CHECK(sweep_win_path_is_removable(NULL, 0) == 0);
    CHECK(sweep_win_path_is_removable("", 0) == 0);

    /* ---- A program's own folder ---- */
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files (x86)\\Acme\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable("D:\\Tools\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable("D:\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users\\alice\\Downloads\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable(LOCAL "\\Programs\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable(LOCAL "\\Foo") == 1);
    CHECK(sweep_win_app_folder_is_removable("C:\\") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Windows") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Windows\\System32") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files (x86)") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\Common Files") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\WindowsApps\\Foo") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\Windows Defender") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\Microsoft Office") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\TMT Clip") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Program Files\\TMT\\Clip") == 0);
    CHECK(sweep_win_app_folder_is_removable(PD) == 0);
    CHECK(sweep_win_app_folder_is_removable(PD "\\Foo") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users\\alice") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users\\alice\\Desktop") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users\\alice\\AppData") == 0);
    CHECK(sweep_win_app_folder_is_removable(LOCAL) == 0);
    CHECK(sweep_win_app_folder_is_removable(LOCAL "\\Programs") == 0);
    CHECK(sweep_win_app_folder_is_removable(LOCAL "\\Microsoft") == 0);
    CHECK(sweep_win_app_folder_is_removable(LOCAL "\\Temp") == 0);
    CHECK(sweep_win_app_folder_is_removable("C:\\Users\\tmt\\Downloads\\Tools\\Foo") == 1);   /* a profile named tmt */
    CHECK(sweep_win_app_folder_is_removable("D:\\Tools\\..\\Windows") == 0);
    CHECK(sweep_win_app_folder_is_removable("D:\\Tools\\Foo\\") == 0);
    CHECK(sweep_win_app_folder_is_removable("Tools\\Foo") == 0);
    CHECK(sweep_win_app_folder_is_removable(NULL) == 0);

    /* ---- Registry keys under HKEY_CURRENT_USER ---- */
    CHECK(sweep_win_regkey_is_removable("Software\\Foo") == 1);
    CHECK(sweep_win_regkey_is_removable("software\\Acme\\Foo") == 1);
    CHECK(sweep_win_regkey_is_removable("Software\\Google\\Chrome") == 1);
    CHECK(sweep_win_regkey_is_removable("Software") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Acme\\Foo\\Bar") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Microsoft") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Microsoft\\Windows") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Classes\\Foo") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Policies\\Foo") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Wow6432Node\\Foo") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Google") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\TMT") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\TMT\\Clip") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\Acme\\TMT Clip") == 0);
    CHECK(sweep_win_regkey_is_removable("System\\Foo") == 0);
    CHECK(sweep_win_regkey_is_removable("Software\\\\Foo") == 0);
    CHECK(sweep_win_regkey_is_removable("Software/Foo") == 0);
    CHECK(sweep_win_regkey_is_removable(NULL) == 0);

    /* ---- Uninstall and autostart commands ---- */
    CHECK(sweep_win_is_guid("{12345678-9ABC-def0-1234-56789abcdef0}") == 1);
    CHECK(sweep_win_is_guid("{12345678-9ABC-def0-1234-56789abcdef}") == 0);
    CHECK(sweep_win_is_guid("12345678-9ABC-def0-1234-56789abcdef0") == 0);
    CHECK(sweep_win_is_guid("{12345678-9ABC-def0-1234-56789abcdeg0}") == 0);
    CHECK(sweep_win_is_guid("{12345678-9ABC-def0-1234-56789abcdef0} /qn") == 0);
    CHECK(sweep_win_is_guid(NULL) == 0);
    {
        size_t start = 99, length = 99;
        CHECK(sweep_win_split_command("\"C:\\Program Files\\Foo\\unins000.exe\" /S", &start, &length) == 1);
        CHECK(start == 1 && length == strlen("C:\\Program Files\\Foo\\unins000.exe"));
        CHECK(sweep_win_split_command("C:\\Program Files\\Foo\\uninstall.exe /S", &start, &length) == 1);
        CHECK(start == 0 && length == strlen("C:\\Program Files\\Foo\\uninstall.exe"));
        CHECK(sweep_win_split_command("  MsiExec.exe /X{1}", &start, &length) == 1);
        CHECK(start == 2 && length == strlen("MsiExec.exe"));
        CHECK(sweep_win_split_command("rundll32 foo.dll,Entry", &start, &length) == 1);
        CHECK(start == 0 && length == strlen("rundll32"));
        CHECK(sweep_win_split_command("\"C:\\Foo\\un.exe", &start, &length) == 0);
        CHECK(sweep_win_split_command("\"\" /S", &start, &length) == 0);
        CHECK(sweep_win_split_command("", &start, &length) == 0);
        CHECK(sweep_win_split_command("   ", &start, &length) == 0);
        CHECK(sweep_win_split_command(NULL, &start, &length) == 0);
    }
    CHECK(sweep_win_path_is_under("C:\\Foo\\bar", "C:\\Foo") == 1);
    CHECK(sweep_win_path_is_under("c:/foo", "C:\\Foo\\") == 1);
    CHECK(sweep_win_path_is_under("C:\\Foobar", "C:\\Foo") == 0);
    CHECK(sweep_win_path_is_under("C:\\Fo", "C:\\Foo") == 0);
    CHECK(sweep_win_path_is_under("C:\\Foo", "") == 0);
    CHECK(sweep_win_path_is_under(NULL, "C:\\Foo") == 0);
    CHECK(sweep_win_command_is_under("\"C:\\Program Files\\Foo\\foo.exe\" --tray", "C:\\Program Files\\Foo") == 1);
    CHECK(sweep_win_command_is_under("C:\\Program Files\\Foo\\bin\\foo.exe -m", "c:\\program files\\foo\\") == 1);
    CHECK(sweep_win_command_is_under("\"C:\\Program Files\\Foobar\\foo.exe\"", "C:\\Program Files\\Foo") == 0);
    CHECK(sweep_win_command_is_under("\"C:\\Program Files\\Foo\"", "C:\\Program Files\\Foo") == 0);
    CHECK(sweep_win_command_is_under("foo.exe", "C:\\Program Files\\Foo") == 0);
    CHECK(sweep_win_command_is_under("\"C:\\Program Files\\Foo\\foo.exe\"", NULL) == 0);

    /* ---- Ticks ---- */
    /* Only an exact, unnoted match of a program that is gone and was not picked as a file. */
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_EXACT, 0, 0, 0) == 1);
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_EXACT, 0, 1, 0) == 0);
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_EXACT, 1, 0, 0) == 0);
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_PREFIX, 0, 0, 0) == 0);
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_NONE, 0, 0, 0) == 0);
    /* A dropped firefox.exe: its name comes from the file, so nothing is ticked for it. */
    CHECK(sweep_win_row_is_default_checked(SWEEP_WIN_MATCH_EXACT, 0, 0, 1) == 0);

    /* ---- Names of other installed programs ---- */
    /* A second firefox.exe while "Mozilla Firefox (x64 en-US)" is installed: the same program. */
    CHECK(sweep_win_name_relation("Firefox", "Mozilla Corporation", "Mozilla Firefox (x64 en-US)", "Mozilla") ==
          SWEEP_WIN_NAME_SAME);
    CHECK(sweep_win_name_relation("Firefox", NULL, "Mozilla Firefox (x64 en-US)", "Mozilla") == SWEEP_WIN_NAME_SAME);
    CHECK(sweep_win_name_relation("Mozilla Firefox", "Mozilla", "Firefox", NULL) == SWEEP_WIN_NAME_SAME);
    CHECK(sweep_win_name_relation("Firefox", NULL, "Firefox en-US", NULL) == SWEEP_WIN_NAME_SAME);
    CHECK(sweep_win_name_relation("Foo 1.2.3 (64-bit)", NULL, "foo version 2.0", NULL) == SWEEP_WIN_NAME_SAME);
    CHECK(sweep_win_name_relation("Firefox", "Mozilla", "Mozilla Firefox Developer Edition", "Mozilla") ==
          SWEEP_WIN_NAME_EXTENDS);
    /* Sibling products that share a folder named exactly like one of them. */
    CHECK(sweep_win_name_relation("Mozilla Firefox (x64 en-US)", "Mozilla", "Firefox Developer Edition (x64 en-US)",
                                  "Mozilla") == SWEEP_WIN_NAME_EXTENDS);
    CHECK(sweep_win_name_relation("Adobe Acrobat", "Adobe Systems Incorporated", "Adobe Acrobat Reader DC",
                                  "Adobe Systems Incorporated") == SWEEP_WIN_NAME_EXTENDS);
    CHECK(sweep_win_name_relation("Adobe Acrobat (64-bit)", "Adobe", "Acrobat Reader", "Adobe Inc.") ==
          SWEEP_WIN_NAME_EXTENDS);
    CHECK(sweep_win_name_relation("Acrobat", "Adobe", "Adobe Acrobat Reader", "Adobe Inc.") == SWEEP_WIN_NAME_EXTENDS);
    /* The longer name is not extended by the shorter one; unrelated names stay unrelated. */
    CHECK(sweep_win_name_relation("Firefox Developer Edition", "Mozilla", "Mozilla Firefox", "Mozilla") ==
          SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation("Mozilla Firefox", "Mozilla", "Mozilla Maintenance Service", "Mozilla") ==
          SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation("Foo", "Acme", "Foobar", "Acme") == SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation("Foo", NULL, "Bar Foo", NULL) == SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation("go", NULL, "go", NULL) == SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation(NULL, NULL, "Foo", NULL) == SWEEP_WIN_NAME_UNRELATED);
    CHECK(sweep_win_name_relation("Foo", NULL, NULL, NULL) == SWEEP_WIN_NAME_UNRELATED);

    /* ---- Whose folder, whose shortcut, whose autostart entry ---- */
    /* Only a folder named after the program is the program's as a whole. */
    CHECK(sweep_win_dir_is_named_after("D:\\Tools\\Foo", "Foo", NULL) == 1);
    CHECK(sweep_win_dir_is_named_after("C:\\Program Files\\Acme Foo", "Foo", "Acme") == 1);
    CHECK(sweep_win_dir_is_named_after("D:\\Tools", "Foo", NULL) == 0);
    CHECK(sweep_win_dir_is_named_after("D:\\Downloads", "Foo", NULL) == 0);
    CHECK(sweep_win_dir_is_named_after("D:\\Tools\\Foo Reader", "Foo", NULL) == 0);
    CHECK(sweep_win_dir_is_named_after("C:\\Program Files\\Adobe", "Adobe Acrobat", "Adobe") == 0);
    CHECK(sweep_win_dir_is_named_after("C:\\Program Files\\Adobe", "Adobe", "Adobe") == 0);   /* a vendor folder */
    CHECK(sweep_win_dir_is_named_after("C:\\Users\\alice\\Desktop", "Desktop", NULL) == 0);
    CHECK(sweep_win_dir_is_named_after("D:\\", "Foo", NULL) == 0);
    CHECK(sweep_win_dir_is_named_after(NULL, "Foo", NULL) == 0);

    /* A broad folder (D:\Tools): only the program's own executable matches. */
    CHECK(sweep_win_target_is_programs("D:\\Tools\\foo.exe", NULL, "D:\\Tools\\foo.exe") == 1);
    CHECK(sweep_win_target_is_programs("d:/tools/FOO.EXE", NULL, "D:\\Tools\\foo.exe") == 1);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\other.exe", NULL, "D:\\Tools\\foo.exe") == 0);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\foo.exe.bak", NULL, "D:\\Tools\\foo.exe") == 0);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\foo.exe\\x.exe", NULL, "D:\\Tools\\foo.exe") == 0);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\other.exe", NULL, NULL) == 0);
    /* A folder named after the program: everything inside it, not the folder itself. */
    CHECK(sweep_win_target_is_programs("D:\\Tools\\Foo\\bin\\helper.exe", "D:\\Tools\\Foo", NULL) == 1);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\Foo", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\Foobar\\x.exe", "D:\\Tools\\Foo", NULL) == 0);
    /* Never a TMT app's, wherever it is. */
    CHECK(sweep_win_target_is_programs("D:\\Tools\\TMT Pulse\\TMT Pulse.exe", "D:\\Tools", NULL) == 0);
    CHECK(sweep_win_target_is_programs("D:\\Tools\\TMT Pulse.exe", NULL, "D:\\Tools\\TMT Pulse.exe") == 0);
    CHECK(sweep_win_target_is_programs("", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_target_is_programs(NULL, "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_path_is_tmt("C:\\Users\\alice\\AppData\\Local\\Programs\\TMT Clip\\TMT Clip.exe") == 1);
    CHECK(sweep_win_path_is_tmt("C:\\Apps\\com.tmt.utilities.pulse\\x.exe") == 1);
    CHECK(sweep_win_path_is_tmt("C:\\Apps\\TMTools\\x.exe") == 0);
    CHECK(sweep_win_path_is_tmt("C:\\Apps\\Foo\\foo.exe") == 0);
    CHECK(sweep_win_path_is_tmt(NULL) == 0);

    /* Autostart values. */
    CHECK(sweep_win_run_entry_is_programs("Foo", "\"D:\\Tools\\Foo\\foo.exe\" --tray", "D:\\Tools\\Foo", NULL) == 1);
    CHECK(sweep_win_run_entry_is_programs("Foo", "D:\\Tools\\foo.exe -m", NULL, "D:\\Tools\\foo.exe") == 1);
    CHECK(sweep_win_run_entry_is_programs("Bar", "\"D:\\Tools\\bar.exe\"", NULL, "D:\\Tools\\foo.exe") == 0);
    CHECK(sweep_win_run_entry_is_programs("Bar", "\"D:\\Tools\\bar.exe\"", NULL, NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("TMT Pulse", "\"D:\\Tools\\Foo\\foo.exe\"", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("com.tmt.utilities.clip", "\"D:\\Tools\\Foo\\foo.exe\"", "D:\\Tools\\Foo",
                                          NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("Pulse", "\"D:\\Tools\\Foo\\TMT Pulse.exe\"", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("", "\"D:\\Tools\\Foo\\foo.exe\"", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("Foo", "", "D:\\Tools\\Foo", NULL) == 0);
    CHECK(sweep_win_run_entry_is_programs("Foo", NULL, "D:\\Tools\\Foo", NULL) == 0);

    /* ---- The user's own folders, wherever they were moved to ---- */
    {
        static const char *const known[] = { "C:\\Users\\alice", "C:\\Users\\alice\\OneDrive\\Desktop",
                                             "D:\\Downloads", "C:\\Users\\alice\\OneDrive", "", NULL,
                                             "E:\\Media\\Pictures" };
        const size_t count = sizeof(known) / sizeof(known[0]);
        CHECK(sweep_win_folder_is_user_folder("D:\\Downloads", known, count) == 1);
        CHECK(sweep_win_folder_is_user_folder("d:/downloads", known, count) == 1);
        CHECK(sweep_win_folder_is_user_folder("C:\\Users\\alice\\OneDrive\\Desktop", known, count) == 1);
        CHECK(sweep_win_folder_is_user_folder("C:\\Users\\alice\\OneDrive", known, count) == 1);
        CHECK(sweep_win_folder_is_user_folder("C:\\Users", known, count) == 1);       /* contains the profile */
        CHECK(sweep_win_folder_is_user_folder("E:\\Media", known, count) == 1);       /* contains Pictures */
        CHECK(sweep_win_folder_is_user_folder("D:\\Downloads\\Foo", known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder("D:\\Downloads2", known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder("D:\\src\\foo", known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder("C:\\Users\\alice\\AppData\\Local\\Foo", known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder("", known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder(NULL, known, count) == 0);
        CHECK(sweep_win_folder_is_user_folder("D:\\Downloads", NULL, 0) == 0);
    }

    /* ---- Another installed program's folder ---- */
    /* A launcher folder with an installed game inside, a source tree with an installed tool. */
    CHECK(sweep_win_row_conflicts_with_install("D:\\Launcher", "D:\\Launcher\\Games\\Bar") == 1);
    CHECK(sweep_win_row_conflicts_with_install("D:\\Launcher", "D:\\Launcher") == 1);
    CHECK(sweep_win_row_conflicts_with_install("C:\\Users\\alice\\AppData\\Local\\Foo",
                                               "C:\\Users\\alice\\AppData\\Local\\Foo\\app-1.2") == 1);
    /* A row inside another program's own folder. */
    CHECK(sweep_win_row_conflicts_with_install("D:\\Apps\\Bar\\Foo", "D:\\Apps\\Bar") == 1);
    /* Inside a folder too broad to be a program's (a drive, an AppData root): no conflict. */
    CHECK(sweep_win_row_conflicts_with_install("C:\\Users\\alice\\AppData\\Local\\Foo", "C:\\") == 0);
    CHECK(sweep_win_row_conflicts_with_install("C:\\Users\\alice\\AppData\\Local\\Foo",
                                               "C:\\Users\\alice\\AppData\\Local") == 0);
    CHECK(sweep_win_row_conflicts_with_install("D:\\Apps\\Foo", "D:\\Apps\\Foobar") == 0);
    CHECK(sweep_win_row_conflicts_with_install("D:\\Apps\\Foo", "") == 0);
    CHECK(sweep_win_row_conflicts_with_install("D:\\Apps\\Foo", NULL) == 0);
    CHECK(sweep_win_row_conflicts_with_install(NULL, "D:\\Apps\\Foo") == 0);

    /* ---- Starting an uninstaller: an allowlist ---- */
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Program Files\\Foo\\unins000.exe") == 1);
    CHECK(sweep_win_uninstaller_path_is_allowed("d:\\Apps\\Foo\\Uninstall.EXE") == 1);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\PROGRA~1\\Foo\\UNWISE.EXE") == 1);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Program Files\\cmd tools\\uninstall.exe") == 1);
    /* Not a full drive-letter path. */
    CHECK(sweep_win_uninstaller_path_is_allowed("uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("Foo\\uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("\\\\server\\share\\uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("\\\\?\\C:\\Foo\\uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:/Foo/uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo/uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\..\\Windows\\System32\\x.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\.\\x.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\\\x.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\x.exe:stream") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\un*.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\\"x.exe") == 0);
    /* Trailing dot or space: Windows drops them, so the name would mean another file. */
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\cmd.exe ") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.exe.") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo \\uninstall.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\cmd .exe") == 0);
    /* Only .exe: no script, no document with a shell verb, nothing without an extension. */
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.bat") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.cmd") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.vbs") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.lnk") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.msi") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall.com") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\uninstall") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Program") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Foo\\.exe") == 0);
    /* Shells, script hosts and programs that run what their arguments name. */
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\cmd.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\CMD.EXE") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Program Files\\PowerShell\\7\\pwsh.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\wscript.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\cscript.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\mshta.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\rundll32.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\regsvr32.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\System32\\msiexec.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("C:\\Windows\\SysWOW64\\MsiExec.exe") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed("") == 0);
    CHECK(sweep_win_uninstaller_path_is_allowed(NULL) == 0);

    {
        size_t start = 99, length = 99, args = 99;
        const char *quoted = "\"C:\\Program Files\\Foo\\unins000.exe\" /S /x";
        const char *plain = "C:\\Program Files\\Foo\\uninstall.exe /S";
        const char *two = "C:\\Tools\\a.exe C:\\Tools\\b.exe /S";
        /* Quoted: the quoted text and nothing else. */
        CHECK(sweep_win_command_candidate(quoted, 0, &start, &length, &args) == 1);
        CHECK(start == 1 && length == strlen("C:\\Program Files\\Foo\\unins000.exe"));
        CHECK(strcmp(quoted + args, "/S /x") == 0);
        CHECK(sweep_win_command_candidate(quoted, 1, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("\"C:\\Foo\\un.exe\"", 0, &start, &length, &args) == 1);
        CHECK(length == strlen("C:\\Foo\\un.exe") && args == strlen("\"C:\\Foo\\un.exe\""));
        /* "cmd.exe " in quotes is a candidate here; the path rule refuses its trailing space. */
        CHECK(sweep_win_command_candidate("\"C:\\Windows\\System32\\cmd.exe \" /c x", 0, &start, &length, &args) == 1);
        CHECK(length == strlen("C:\\Windows\\System32\\cmd.exe "));
        CHECK(sweep_win_command_candidate("\"C:\\Foo\\un.exe", 0, &start, &length, &args) == 0);    /* not closed */
        CHECK(sweep_win_command_candidate("\"\" /S", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("\"C:\\Foo\\un.exe\"/S", 0, &start, &length, &args) == 0);
        /* Unquoted with spaces: every prefix that ends in ".exe". */
        CHECK(sweep_win_command_candidate(plain, 0, &start, &length, &args) == 1);
        CHECK(start == 0 && length == strlen("C:\\Program Files\\Foo\\uninstall.exe"));
        CHECK(strcmp(plain + args, "/S") == 0);
        CHECK(sweep_win_command_candidate(plain, 1, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate(two, 0, &start, &length, &args) == 1);
        CHECK(length == strlen("C:\\Tools\\a.exe"));
        CHECK(sweep_win_command_candidate(two, 1, &start, &length, &args) == 1);
        CHECK(length == strlen("C:\\Tools\\a.exe C:\\Tools\\b.exe"));
        CHECK(strcmp(two + args, "/S") == 0);
        CHECK(sweep_win_command_candidate(two, 2, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("  C:\\Foo\\un.exe", 0, &start, &length, &args) == 1);
        CHECK(start == 2 && length == strlen("C:\\Foo\\un.exe"));
        /* Nothing is appended: no ".exe", no candidate (uninstall.bat, C:\Program, rundll32). */
        CHECK(sweep_win_command_candidate("C:\\Program Files\\Foo\\uninstall /S", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("C:\\Foo\\uninstall.bat", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("rundll32 foo.dll,Entry", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("C:\\Foo\\un.exe.bak", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate(".exe", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate(NULL, 0, &start, &length, &args) == 0);
        /* "msiexec /i http..." names msiexec.exe only when written so, and that name is refused. */
        CHECK(sweep_win_command_candidate("msiexec /i http://example.invalid/x.msi", 0, &start, &length, &args) == 0);
        CHECK(sweep_win_command_candidate("MsiExec.exe /I{1}", 0, &start, &length, &args) == 1);
        CHECK(sweep_win_uninstaller_path_is_allowed("MsiExec.exe") == 0);
    }
    {
        /* The only usable candidate is started; two usable ones are ambiguous. */
        const int none[] = { 0, 0 }, first[] = { 1, 0 }, second[] = { 0, 1 }, both[] = { 1, 1 };
        const int three[] = { 0, 0, 1 };
        CHECK(sweep_win_command_pick(none, 2) == -1);
        CHECK(sweep_win_command_pick(first, 2) == 0);
        CHECK(sweep_win_command_pick(second, 2) == 1);
        CHECK(sweep_win_command_pick(both, 2) == -1);
        CHECK(sweep_win_command_pick(three, 3) == 2);
        CHECK(sweep_win_command_pick(first, 0) == -1);
        CHECK(sweep_win_command_pick(NULL, 2) == -1);
    }

    /* Icons are read from drive-letter paths only (the app layer adds "a fixed drive"). */
    CHECK(sweep_win_path_is_drive_path("C:\\Program Files\\Foo\\foo.exe") == 1);
    CHECK(sweep_win_path_is_drive_path("\\\\server\\share\\foo.ico") == 0);
    CHECK(sweep_win_path_is_drive_path("\\\\?\\UNC\\server\\share\\foo.ico") == 0);
    CHECK(sweep_win_path_is_drive_path("C:\\\\server\\foo.ico") == 0);
    CHECK(sweep_win_path_is_drive_path("C:foo.ico") == 0);
    CHECK(sweep_win_path_is_drive_path("foo.ico") == 0);
    CHECK(sweep_win_path_is_drive_path("C:\\") == 0);
    CHECK(sweep_win_path_is_drive_path("") == 0);
    CHECK(sweep_win_path_is_drive_path(NULL) == 0);

    /* ---- Registry export: when a REG_SZ is written as a quoted string ---- */
    {
        static const unsigned char plain[] = { 'F', 0, 'o', 0, 'o', 0, 0, 0 };
        static const unsigned char empty[] = { 0, 0 };
        static const unsigned char embedded[] = { 'F', 0, 0, 0, 'o', 0, 0, 0 };
        static const unsigned char unterminated[] = { 'F', 0, 'o', 0 };
        static const unsigned char odd[] = { 'F', 0, 'o', 0, 0 };
        static const unsigned char newline[] = { 'F', 0, '\n', 0, 'o', 0, 0, 0 };
        static const unsigned char high[] = { 0x00, 0x01, 0x41, 0x00, 0, 0 };   /* U+0100, 'A' */
        CHECK(sweep_win_reg_sz_is_plain(plain, sizeof(plain)) == 1);
        CHECK(sweep_win_reg_sz_is_plain(empty, sizeof(empty)) == 1);
        CHECK(sweep_win_reg_sz_is_plain(high, sizeof(high)) == 1);
        CHECK(sweep_win_reg_sz_is_plain(embedded, sizeof(embedded)) == 0);
        CHECK(sweep_win_reg_sz_is_plain(unterminated, sizeof(unterminated)) == 0);
        CHECK(sweep_win_reg_sz_is_plain(odd, sizeof(odd)) == 0);
        CHECK(sweep_win_reg_sz_is_plain(newline, sizeof(newline)) == 0);
        CHECK(sweep_win_reg_sz_is_plain(plain, 0) == 0);
        CHECK(sweep_win_reg_sz_is_plain(NULL, 2) == 0);
    }

    return TEST_RESULT();
}
