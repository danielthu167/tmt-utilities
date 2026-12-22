// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "clip_search.h"
#include "test_util.h"

#include <string.h>

static char g_fold[256];

static const char *fold(const char *s)
{
    clip_search_fold(s, strlen(s), g_fold, sizeof g_fold);
    return g_fold;
}

/* Parses `query` and matches it against an already folded haystack. */
static int match(const char *query, ClipKind kind, const char *haystack)
{
    ClipSearchQuery q;
    clip_search_parse(&q, query, strlen(query));
    return clip_search_match(&q, kind, haystack, strlen(haystack));
}

int main(void)
{
    /* Folding: case, Vietnamese diacritics, d-stroke, NFD combining marks. */
    CHECK_STR(fold("Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t \xc4\x90\xe1\xba\xb8P"), "tieng viet dep");
    CHECK_STR(fold("e\xcc\x81"), "e");
    CHECK_STR(fold("\xc4\x91\xc3\xa0 N\xe1\xba\xb4ng"), "da nang");
    CHECK_STR(fold("Caf\xc3\xa9 \xc3\x9c"), "cafe u");
    CHECK_STR(fold("\xe4\xb8\xad"), "\xe4\xb8\xad");   /* CJK passes through */

    /* Folding never overflows cap nor splits a UTF-8 sequence. */
    {
        char small[4];
        size_t n = clip_search_fold("ab\xe4\xb8\xad", 5, small, sizeof small);
        CHECK(n == 2);
        CHECK_STR(small, "ab");
        n = clip_search_fold("abc", 3, small, 1);
        CHECK(n == 0);
        CHECK_STR(small, "");
    }

    /* Empty query matches everything. */
    CHECK(match("", CLIP_KIND_IMAGE, "") == 1);
    CHECK(match("   ", CLIP_KIND_TEXT, "x") == 1);

    /* Kind keyword prefixes (>= 2 chars). */
    CHECK(match("lin", CLIP_KIND_LINK, "") == 1);
    CHECK(match("lin", CLIP_KIND_TEXT, "") == 0);
    CHECK(match("lin", CLIP_KIND_IMAGE, "") == 0);
    CHECK(match("l", CLIP_KIND_LINK, "") == 0);
    CHECK(match("im", CLIP_KIND_IMAGE, "") == 1);
    CHECK(match("hinh", CLIP_KIND_IMAGE, "") == 1);
    CHECK(match("\xe1\xba\xa2nh", CLIP_KIND_IMAGE, "") == 1);
    CHECK(match("fi", CLIP_KIND_FILE, "") == 1);
    CHECK(match("tep", CLIP_KIND_FILE, "") == 1);
    CHECK(match("pass", CLIP_KIND_PASSWORD, "") == 1);
    CHECK(match("mat khau", CLIP_KIND_PASSWORD, "") == 1);
    CHECK(match("pass", CLIP_KIND_TEXT, "") == 0);
    CHECK(match("hunter", CLIP_KIND_PASSWORD, fold("hunter2")) == 1);
    CHECK(match("TEXT", CLIP_KIND_TEXT, "") == 1);

    /* Multi-word keywords via adjacent pairs. */
    CHECK(match("van ban", CLIP_KIND_TEXT, "") == 1);
    CHECK(match("V\xc4\x83n b\xe1\xba\xa3n", CLIP_KIND_TEXT, "") == 1);
    CHECK(match("van ban github", CLIP_KIND_TEXT, "see github.com") == 1);
    CHECK(match("van ban github", CLIP_KIND_TEXT, "nothing") == 0);
    CHECK(match("lien ket", CLIP_KIND_LINK, "") == 1);

    /* Keyword AND text. */
    CHECK(match("lin github", CLIP_KIND_LINK, "https://github.com") == 1);
    CHECK(match("lin github", CLIP_KIND_LINK, "https://apple.com") == 0);

    /* Text: substring of the folded haystack. */
    CHECK(match("safari", CLIP_KIND_IMAGE, "safari\ncom.apple.safari") == 1);
    CHECK(match("report", CLIP_KIND_FILE, fold("/Users/x/Report.pdf")) == 1);
    CHECK(match("bao cao", CLIP_KIND_FILE, fold("/Users/x/B\xc3\xa1o c\xc3\xa1o.pdf")) == 1);
    CHECK(match("tieng", CLIP_KIND_TEXT, fold("Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t")) == 1);
    CHECK(match("zzz", CLIP_KIND_TEXT, "abc") == 0);

    return TEST_RESULT();
}
