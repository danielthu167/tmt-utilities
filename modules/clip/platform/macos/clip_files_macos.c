// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * POSIX file ops for the Clip store. Names are single path components;
 * anything with '/' or starting with '.' is rejected so a corrupt index
 * can never point outside the store directory.
 */
#include "clip_platform.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int valid_name(const char *name)
{
    return name[0] != '\0' && name[0] != '.' && strchr(name, '/') == NULL;
}

int clip_platform_files_path(const ClipPlatformFiles *f, const char *name, char *buf, size_t size)
{
    int n;
    if (!valid_name(name))
        return -1;
    n = snprintf(buf, size, "%s/%s", f->dir, name);
    return n > 0 && (size_t)n < size ? 0 : -1;
}

static long read_file(void *ctx, const char *name, unsigned char *buf, size_t cap)
{
    char path[1100];
    FILE *fp;
    size_t n;

    if (clip_platform_files_path(ctx, name, path, sizeof(path)) != 0)
        return -1;
    fp = fopen(path, "rb");
    if (!fp)
        return -1;
    n = fread(buf, 1, cap, fp);
    if (ferror(fp)) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return (long)n;
}

static int write_file(void *ctx, const char *name, const unsigned char *data, size_t len)
{
    char path[1100];
    FILE *fp;
    int ok;

    if (clip_platform_files_path(ctx, name, path, sizeof(path)) != 0)
        return -1;
    fp = fopen(path, "wb");
    if (!fp)
        return -1;
    ok = fwrite(data, 1, len, fp) == len;
    ok = fclose(fp) == 0 && ok;
    return ok ? 0 : -1;
}

static int rename_file(void *ctx, const char *from, const char *to)
{
    char a[1100], b[1100];
    if (clip_platform_files_path(ctx, from, a, sizeof(a)) != 0 ||
        clip_platform_files_path(ctx, to, b, sizeof(b)) != 0)
        return -1;
    return rename(a, b) == 0 ? 0 : -1;
}

static int remove_file(void *ctx, const char *name)
{
    char path[1100];
    if (clip_platform_files_path(ctx, name, path, sizeof(path)) != 0)
        return -1;
    return unlink(path) == 0 || errno == ENOENT ? 0 : -1;
}

static int file_exists(void *ctx, const char *name)
{
    char path[1100];
    struct stat st;
    if (clip_platform_files_path(ctx, name, path, sizeof(path)) != 0)
        return 0;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void list_files(void *ctx, void (*fn)(void *, const char *, int64_t), void *arg)
{
    const ClipPlatformFiles *f = ctx;
    char path[1100];
    struct dirent *e;
    struct stat st;
    DIR *d = opendir(f->dir);
    if (!d)
        return;
    while ((e = readdir(d)) != NULL) {
        if (clip_platform_files_path(f, e->d_name, path, sizeof(path)) == 0 && lstat(path, &st) == 0 &&
            S_ISREG(st.st_mode))
            fn(arg, e->d_name, (int64_t)st.st_mtime);
    }
    closedir(d);
}

static int make_dirs(char *path)
{
    char *p;
    for (p = path + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(path, 0700) != 0 && errno != EEXIST)
                return -1;
            *p = '/';
        }
    }
    return mkdir(path, 0700) == 0 || errno == EEXIST ? 0 : -1;
}

int clip_platform_files_init(ClipPlatformFiles *f, const char *dir)
{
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
    {
        char tmp[1024];
        memcpy(tmp, f->dir, (size_t)n + 1);
        return make_dirs(tmp);
    }
}
