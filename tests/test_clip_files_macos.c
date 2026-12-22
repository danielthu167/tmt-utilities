// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_platform.h"
#include "test_util.h"

#include <stdio.h>
#include <unistd.h>

int main(void)
{
    static ClipPlatformFiles f;
    char dir[512];
    char path[1100];
    unsigned char buf[16];
    const ClipFileOps *ops = &f.ops;

    snprintf(dir, sizeof(dir), "clip_files_test_%d/nested", (int)getpid());
    CHECK(clip_platform_files_init(&f, dir) == 0);

    CHECK(ops->file_exists(ops->ctx, "a") == 0);
    CHECK(ops->read_file(ops->ctx, "a", buf, sizeof(buf)) == -1);
    CHECK(ops->write_file(ops->ctx, "a", (const unsigned char *)"hello", 5) == 0);
    CHECK(ops->file_exists(ops->ctx, "a") == 1);
    CHECK(ops->read_file(ops->ctx, "a", buf, sizeof(buf)) == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK(ops->read_file(ops->ctx, "a", buf, 2) == 2);

    CHECK(ops->write_file(ops->ctx, "b", (const unsigned char *)"x", 1) == 0);
    CHECK(ops->rename_file(ops->ctx, "a", "b") == 0);          /* replaces b */
    CHECK(ops->file_exists(ops->ctx, "a") == 0);
    CHECK(ops->read_file(ops->ctx, "b", buf, sizeof(buf)) == 5);

    CHECK(ops->remove_file(ops->ctx, "b") == 0);
    CHECK(ops->remove_file(ops->ctx, "b") == 0);               /* already gone is fine */

    /* Names cannot escape the directory. */
    CHECK(ops->write_file(ops->ctx, "../evil", (const unsigned char *)"x", 1) != 0);
    CHECK(ops->write_file(ops->ctx, "sub/x", (const unsigned char *)"x", 1) != 0);
    CHECK(clip_platform_files_path(&f, "c.png", path, sizeof(path)) == 0);
    CHECK(strstr(path, "/nested/c.png") != NULL);

    rmdir(dir);
    *strrchr(dir, '/') = '\0';   /* remove the parent too: leave no residue in build/tests */
    rmdir(dir);
    return TEST_RESULT();
}
