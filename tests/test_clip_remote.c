// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_remote.h"
#include "test_util.h"

#include <stdint.h>

int main(void)
{
    /* Only an image from another device with no image data yet gets data added. */
    CHECK(clip_remote_should_add_image_data(1, 1, 0) == 1);

    CHECK(clip_remote_should_add_image_data(1, 1, 1) == 0);   /* already has image data */
    CHECK(clip_remote_should_add_image_data(1, 0, 0) == 0);   /* text / file from a device */
    CHECK(clip_remote_should_add_image_data(1, 0, 1) == 0);
    CHECK(clip_remote_should_add_image_data(0, 1, 0) == 0);   /* copied on this Mac */
    CHECK(clip_remote_should_add_image_data(0, 1, 1) == 0);
    CHECK(clip_remote_should_add_image_data(0, 0, 0) == 0);
    CHECK(clip_remote_should_add_image_data(0, 0, 1) == 0);

    /* Any non-zero value counts as true. */
    CHECK(clip_remote_should_add_image_data(2, 5, 0) == 1);

    /* The original file goes back on the clipboard only when it is not empty
     * and within the cap. */
    CHECK(clip_remote_source_fits(0) == 0);
    CHECK(clip_remote_source_fits(1) == 1);
    CHECK(clip_remote_source_fits(5u * 1024u * 1024u) == 1);   /* a phone photo */
    CHECK(clip_remote_source_fits(CLIP_REMOTE_MAX_SOURCE_BYTES) == 1);
    CHECK(clip_remote_source_fits((uint64_t)CLIP_REMOTE_MAX_SOURCE_BYTES + 1u) == 0);
    CHECK(clip_remote_source_fits(UINT64_MAX) == 0);

    /* TIFF (uncompressed) only up to the pixel budget. */
    CHECK(clip_remote_tiff_fits(4032, 3024) == 1);   /* 12 MP phone photo */
    CHECK(clip_remote_tiff_fits(4096, 4096) == 1);   /* exactly the budget */
    CHECK(clip_remote_tiff_fits(4096, 4097) == 0);
    CHECK(clip_remote_tiff_fits(5712, 4284) == 0);   /* 24 MP */
    CHECK(clip_remote_tiff_fits(8064, 6048) == 0);   /* 48 MP */
    CHECK(clip_remote_tiff_fits(0, 100) == 0);
    CHECK(clip_remote_tiff_fits(100, 0) == 0);
    CHECK(clip_remote_tiff_fits(UINT32_MAX, UINT32_MAX) == 0);   /* no overflow */

    return TEST_RESULT();
}
