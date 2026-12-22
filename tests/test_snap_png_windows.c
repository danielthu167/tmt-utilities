// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* snap_image_write_png on Windows: a failed write never touches a file that was already at
 * the path, and leaves no temporary file behind. Windows only. */
#include "snap_dib_windows.h"
#include "snap_platform.h"
#include "test_util.h"

#include <windows.h>

static wchar_t g_wpath[MAX_PATH + 64];
static char g_path[(MAX_PATH + 64) * 3];

static void put_file(const char *text)
{
    HANDLE f = CreateFileW(g_wpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD done = 0;

    CHECK(f != INVALID_HANDLE_VALUE);
    if (f == INVALID_HANDLE_VALUE)
        return;
    CHECK(WriteFile(f, text, (DWORD)strlen(text), &done, NULL) && done == strlen(text));
    CloseHandle(f);
}

/* The first bytes of the file as a string ("" when it cannot be read). */
static const char *head(void)
{
    static char buf[32];
    HANDLE f = CreateFileW(g_wpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD done = 0;

    memset(buf, 0, sizeof(buf));
    if (f != INVALID_HANDLE_VALUE) {
        if (!ReadFile(f, buf, sizeof(buf) - 1, &done, NULL))
            buf[0] = '\0';
        CloseHandle(f);
    }
    return buf;
}

static int temp_files(void)
{
    wchar_t pattern[MAX_PATH + 80];
    WIN32_FIND_DATAW found;
    HANDLE find;
    int n = 0;

    lstrcpyW(pattern, g_wpath);
    lstrcatW(pattern, L".*.tmp");
    find = FindFirstFileW(pattern, &found);
    if (find == INVALID_HANDLE_VALUE)
        return 0;
    do {
        n++;
    } while (FindNextFileW(find, &found));
    FindClose(find);
    return n;
}

int main(void)
{
    SnapImage *im = snap_dib_image_new(4, 3), *back;
    SnapImage empty = { 0, 0, NULL };
    wchar_t dir[MAX_PATH];
    HANDLE held;
    double scale = 0;
    DWORD n = GetTempPathW(MAX_PATH, dir);

    CHECK(im != NULL && n > 0 && n < MAX_PATH);
    if (!im || n == 0 || n >= MAX_PATH)
        return 1;
    wsprintfW(g_wpath, L"%lstmt-snap-png-test-%lu.png", dir, (unsigned long)GetCurrentProcessId());
    CHECK(WideCharToMultiByte(CP_UTF8, 0, g_wpath, -1, g_path, (int)sizeof(g_path), NULL, NULL) > 0);

    /* An image that cannot be encoded: the file that was there stays as it was. */
    put_file("keep me");
    CHECK(snap_image_write_png(&empty, g_path, 1.0) == SNAP_ERR_IO);
    CHECK_STR(head(), "keep me");
    CHECK(temp_files() == 0);

    /* The file cannot be replaced (held open without sharing): still untouched. */
    held = CreateFileW(g_wpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(snap_image_write_png(im, g_path, 1.0) == SNAP_ERR_IO);
    if (held != INVALID_HANDLE_VALUE)
        CloseHandle(held);
    CHECK_STR(head(), "keep me");
    CHECK(temp_files() == 0);

    /* A good write replaces it with the PNG. */
    CHECK(snap_image_write_png(im, g_path, 2.0) == SNAP_OK);
    CHECK(memcmp(head(), "\x89PNG", 4) == 0);
    CHECK(temp_files() == 0);
    back = snap_image_read(g_path, &scale);
    CHECK(back && snap_image_width(back) == 4 && snap_image_height(back) == 3);
    if (back)
        snap_image_release(back);

    /* Nothing at the path and nowhere to write: an error, and still nothing there. */
    DeleteFileW(g_wpath);
    CHECK(snap_image_write_png(&empty, g_path, 1.0) == SNAP_ERR_IO);
    CHECK(GetFileAttributesW(g_wpath) == INVALID_FILE_ATTRIBUTES);
    CHECK(temp_files() == 0);
    CHECK(snap_image_write_png(NULL, g_path, 1.0) == SNAP_ERR_INVALID);

    snap_image_release(im);
    return TEST_RESULT();
}
