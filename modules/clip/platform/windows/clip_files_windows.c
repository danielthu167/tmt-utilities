// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Win32 file ops for the Clip store. Names are single path components; anything with a
 * separator, a drive colon or a leading '.' is rejected so a corrupt index can never
 * point outside the store directory.
 */
#include "clip_platform.h"
#include "clip_files_windows.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef TMT_BUNDLE_ID
#define TMT_BUNDLE_ID "com.tmt.utilities"
#endif

static int valid_name(const char *name)
{
    return name[0] != '\0' && name[0] != '.' && strpbrk(name, "/\\:") == NULL;
}

int clip_platform_files_path(const ClipPlatformFiles *f, const char *name, char *buf, size_t size)
{
    int n;
    if (!valid_name(name))
        return -1;
    n = snprintf(buf, size, "%s\\%s", f->dir, name);
    return n > 0 && (size_t)n < size ? 0 : -1;
}

static int wide_path(const ClipPlatformFiles *f, const char *name, wchar_t *w, int cap)
{
    char path[1100];
    if (clip_platform_files_path(f, name, path, sizeof(path)) != 0)
        return -1;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, cap) > 0 ? 0 : -1;
}

static long read_file(void *ctx, const char *name, unsigned char *buf, size_t cap)
{
    wchar_t w[1100];
    HANDLE h;
    size_t total = 0;

    if (wide_path(ctx, name, w, 1100) != 0)
        return -1;
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    while (total < cap) {
        DWORD want = (DWORD)(cap - total > 0x40000000u ? 0x40000000u : cap - total), got = 0;
        if (!ReadFile(h, buf + total, want, &got, NULL)) {
            CloseHandle(h);
            return -1;
        }
        if (got == 0)
            break;
        total += got;
    }
    CloseHandle(h);
    return (long)total;
}

static int write_file(void *ctx, const char *name, const unsigned char *data, size_t len)
{
    wchar_t w[1100];
    HANDLE h;
    size_t done = 0;
    int ok = 1;

    if (wide_path(ctx, name, w, 1100) != 0)
        return -1;
    h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    while (done < len && ok) {
        DWORD want = (DWORD)(len - done > 0x40000000u ? 0x40000000u : len - done), put = 0;
        ok = WriteFile(h, data + done, want, &put, NULL) && put > 0;
        done += put;
    }
    ok = CloseHandle(h) && ok;
    return ok ? 0 : -1;
}

static int rename_file(void *ctx, const char *from, const char *to)
{
    wchar_t a[1100], b[1100];
    if (wide_path(ctx, from, a, 1100) != 0 || wide_path(ctx, to, b, 1100) != 0)
        return -1;
    return MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}

static int remove_file(void *ctx, const char *name)
{
    wchar_t w[1100];
    DWORD err;
    if (wide_path(ctx, name, w, 1100) != 0)
        return -1;
    if (DeleteFileW(w))
        return 0;
    err = GetLastError();
    return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ? 0 : -1;
}

static int file_exists(void *ctx, const char *name)
{
    wchar_t w[1100];
    DWORD attrs;
    if (wide_path(ctx, name, w, 1100) != 0)
        return 0;
    attrs = GetFileAttributesW(w);
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static void list_files(void *ctx, void (*fn)(void *, const char *, int64_t), void *arg)
{
    wchar_t w[1100];
    WIN32_FIND_DATAW data;
    HANDLE find;
    size_t n;

    if (wide_path(ctx, "x", w, 1100) != 0)
        return;
    n = wcslen(w);
    w[n - 1] = L'*';   /* "<dir>\\x" -> "<dir>\\*" */
    find = FindFirstFileW(w, &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        char name[MAX_PATH * 3 + 1];
        ULONGLONG t = ((ULONGLONG)data.ftLastWriteTime.dwHighDateTime << 32) | data.ftLastWriteTime.dwLowDateTime;
        if (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (WideCharToMultiByte(CP_UTF8, 0, data.cFileName, -1, name, (int)sizeof(name), NULL, NULL) > 0)
            fn(arg, name, (int64_t)(t / 10000000ULL) - 11644473600LL);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

/* Creates every missing level of an absolute path. */
static int make_dirs(wchar_t *path)
{
    wchar_t *p;
    for (p = path + 3; *p; p++) {   /* skip the drive root */
        if (*p == L'\\' || *p == L'/') {
            wchar_t c = *p;
            *p = L'\0';
            if (!CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
                return -1;
            *p = c;
        }
    }
    return CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : -1;
}

int clip_platform_files_init(ClipPlatformFiles *f, const char *dir)
{
    wchar_t w[1100];
    int n = snprintf(f->dir, sizeof(f->dir), "%s", dir);
    if (n <= 0 || (size_t)n >= sizeof(f->dir))
        return -1;
    f->ops.ctx = f;
    f->ops.read_file = read_file;
    f->ops.write_file = write_file;
    f->ops.rename_file = rename_file;
    f->ops.remove_file = remove_file;
    f->ops.file_exists = file_exists;
    f->ops.list_files = list_files;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, f->dir, -1, w, 1100) <= 0 || wcslen(w) < 3)
        return -1;
    return make_dirs(w);
}

static int dir_under(LPCWSTR variable, char *buf, size_t size, wchar_t *wide, int cap)
{
    wchar_t base[520];
    char utf8[1000];
    DWORD n = GetEnvironmentVariableW(variable, base, 520);
    int k;
    if (n == 0 || n >= 520 || WideCharToMultiByte(CP_UTF8, 0, base, -1, utf8, (int)sizeof(utf8), NULL, NULL) <= 0)
        return -1;
    k = snprintf(buf, size, "%s\\%s", utf8, TMT_BUNDLE_ID);
    if (k <= 0 || (size_t)k >= size)
        return -1;
    return MultiByteToWideChar(CP_UTF8, 0, buf, -1, wide, cap) > 0 ? 0 : -1;
}

int clip_platform_windows_default_dir(char *buf, size_t size)
{
    char old_dir[1100];
    wchar_t w[1100], old_w[1100];

    if (dir_under(L"LOCALAPPDATA", buf, size, w, 1100) != 0)
        return -1;
    /* Earlier versions kept the history in the roaming profile: move it once. */
    if (GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES &&
        dir_under(L"APPDATA", old_dir, sizeof(old_dir), old_w, 1100) == 0 &&
        GetFileAttributesW(old_w) != INVALID_FILE_ATTRIBUTES && !MoveFileExW(old_w, w, MOVEFILE_WRITE_THROUGH)) {
        int k = snprintf(buf, size, "%s", old_dir);   /* cannot move: keep using it */
        return k > 0 && (size_t)k < size ? 0 : -1;
    }
    return 0;
}
