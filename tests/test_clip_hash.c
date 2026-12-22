// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_hash.h"
#include "test_util.h"

int main(void)
{
    /* Published FNV-1a 64-bit test vectors. */
    CHECK(clip_hash_bytes("", 0) == 0xcbf29ce484222325ull);
    CHECK(clip_hash_bytes("a", 1) == 0xaf63dc4c8601ec8cull);
    CHECK(clip_hash_bytes("foobar", 6) == 0x85944171f73967e8ull);
    CHECK(clip_hash_bytes("foobar", 6) != clip_hash_bytes("foobaz", 6));
    return TEST_RESULT();
}
