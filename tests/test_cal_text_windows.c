// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cal_text.h"
#include "test_util.h"

#ifndef CAL_TEST_RC
#error "CAL_TEST_RC must point at resources/windows/app.rc"
#endif

static void test_format(void)
{
    char out[CAL_TEXT_MAX];
    const int ints[3] = { 0, 30, 9 };
    const char *strs[1] = { "Wed" };

    cal_text_format(out, sizeof(out), "%1$ls %2$d/%3$d", ints, 3, strs, 1);
    CHECK_STR(out, "Wed 30/9");
    cal_text_format(out, sizeof(out), "%2$d%% %1$s", ints, 3, strs, 1);
    CHECK_STR(out, "30% Wed");
    cal_text_format(out, sizeof(out), "%4$d|%2$ls|", ints, 3, strs, 1); /* out of range: empty */
    CHECK_STR(out, "||");
    cal_text_format(out, sizeof(out), "abc", NULL, 0, NULL, 0);
    CHECK_STR(out, "abc");
    CHECK(cal_text_format(out, 4, "abcdef", NULL, 0, NULL, 0) == 6 || strlen(out) == 3);
    CHECK_STR(out, "abc");
}

static void test_status(void)
{
    char out[CAL_TEXT_MAX];
    const char *st = "%1$ls %2$d/%3$d", *lt = "%1$d/%2$d L", *vt = "%1$d/%2$d \xC3\x82L";

    cal_text_status(out, sizeof(out), CAL_STATUS_BOTH, st, "Wed", 30, 9, lt, 20, 8, NULL);
    CHECK_STR(out, "Wed 30/9 \xC2\xB7 20/8 L");
    cal_text_status(out, sizeof(out), CAL_STATUS_BOTH, st, "Wed", 30, 9, lt, 20, 8, "10:05");
    CHECK_STR(out, "Wed 30/9 \xC2\xB7 20/8 L 10:05");
    cal_text_status(out, sizeof(out), CAL_STATUS_LUNAR, st, "Wed", 30, 9, vt, 20, 8, "");
    CHECK_STR(out, "20/8 \xC3\x82L");
    cal_text_status(out, sizeof(out), CAL_STATUS_SOLAR, st, "Wed", 30, 9, lt, 20, 8, "10:05");
    CHECK_STR(out, "Wed 30/9 10:05");
    /* No lunar date: the solar date alone, whatever the format. */
    cal_text_status(out, sizeof(out), CAL_STATUS_LUNAR, st, "Wed", 30, 9, NULL, 0, 0, NULL);
    CHECK_STR(out, "Wed 30/9");
    /* Icon only: empty. Unknown formats act as "both". */
    CHECK(cal_text_status(out, sizeof(out), CAL_STATUS_ICON, st, "Wed", 30, 9, lt, 20, 8, "10:05") == 0);
    CHECK_STR(out, "");
    cal_text_status(out, sizeof(out), 99, st, "Wed", 30, 9, lt, 20, 8, NULL);
    CHECK_STR(out, "Wed 30/9 \xC2\xB7 20/8 L");
    /* Truncation stays on a UTF-8 boundary: "Wed 30/9 " + 2-byte dot would be 11 bytes. */
    cal_text_status(out, 11, CAL_STATUS_BOTH, st, "Wed", 30, 9, lt, 20, 8, NULL);
    CHECK_STR(out, "Wed 30/9 ");
}

static void test_icon(void)
{
    char day[CAL_ICON_TEXT_MAX], month[CAL_ICON_TEXT_MAX];

    /* Both: the lunar day, with the month once the icon has room for it. */
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 20, 8, 16, day, month) == 1);
    CHECK_STR(day, "20");
    CHECK_STR(month, "");
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 20, 8, CAL_ICON_MONTH_MIN_PX, day, month) == 1);
    CHECK_STR(day, "20");
    CHECK_STR(month, "8");
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 1, 12, 32, day, month) == 1);
    CHECK_STR(day, "1");
    CHECK_STR(month, "12");
    /* Lunar: the day alone at any size. */
    CHECK(cal_text_icon(CAL_STATUS_LUNAR, 30, 1, 20, 8, 48, day, month) == 1);
    CHECK_STR(day, "20");
    CHECK_STR(month, "");
    /* Solar: the solar day. */
    CHECK(cal_text_icon(CAL_STATUS_SOLAR, 30, 1, 20, 8, 48, day, month) == 1);
    CHECK_STR(day, "30");
    CHECK_STR(month, "");
    /* No lunar date: the solar day, whatever the format. */
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 7, 0, 0, 0, 48, day, month) == 1);
    CHECK_STR(day, "7");
    CHECK_STR(month, "");
    CHECK(cal_text_icon(CAL_STATUS_LUNAR, 7, 0, 0, 0, 16, day, month) == 1);
    CHECK_STR(day, "7");
    /* Icon only: the app icon. Unknown formats act as "both". */
    CHECK(cal_text_icon(CAL_STATUS_ICON, 30, 1, 20, 8, 48, day, month) == 0);
    CHECK_STR(day, "");
    CHECK_STR(month, "");
    CHECK(cal_text_icon(99, 30, 1, 20, 8, 48, day, month) == 1);
    CHECK_STR(day, "20");
    CHECK_STR(month, "8");
    /* Out of range values never reach the icon. */
    CHECK(cal_text_icon(CAL_STATUS_LUNAR, 30, 1, 0, 8, 48, day, month) == 0);
    CHECK_STR(day, "");
    CHECK(cal_text_icon(CAL_STATUS_SOLAR, 32, 1, 20, 8, 48, day, month) == 0);
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 20, 13, 48, day, month) == 1);
    CHECK_STR(month, "");
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 20, 8, 48, NULL, month) == 0);
    CHECK(cal_text_icon(CAL_STATUS_BOTH, 30, 1, 20, 8, 48, day, NULL) == 0);
}

static void test_list(void)
{
    char out[32];
    const char *l = "Gi\xC3\xA1p|\xE1\xBA\xA4t|B\xC3\xADnh";

    CHECK(cal_text_list_count(l) == 3);
    CHECK(cal_text_list_count("") == 0);
    CHECK(cal_text_list_count(NULL) == 0);
    CHECK(cal_text_list_item(l, 0, out, sizeof(out)) == 5);
    CHECK_STR(out, "Gi\xC3\xA1p");
    CHECK(cal_text_list_item(l, 2, out, sizeof(out)) == 5);
    CHECK_STR(out, "B\xC3\xADnh");
    CHECK(cal_text_list_item(l, 3, out, sizeof(out)) == -1);
    CHECK_STR(out, "");
    CHECK(cal_text_list_item(l, -1, out, sizeof(out)) == -1);
    CHECK(cal_text_list_item("a||c", 1, out, sizeof(out)) == 0);
    CHECK_STR(out, "");
    /* Truncation never splits a sequence: "Gi\xC3\xA1p" in 4 bytes keeps "Gi". */
    cal_text_list_item(l, 0, out, 4);
    CHECK_STR(out, "Gi");
}

typedef struct {
    const char *name;
    int count;
} PackedList;

/* Entries of one packed list in a language section of app.rc, -1 when missing. */
static int rc_list_count(const char *rc, const char *lang_marker, const char *id)
{
    const char *sec = strstr(rc, lang_marker);
    const char *end, *line, *q;
    char key[64];
    int n = 1;
    if (!sec)
        return -1;
    end = strstr(sec + 1, "\nLANGUAGE ");
    snprintf(key, sizeof(key), "\n  %s ", id);
    line = strstr(sec, key);
    if (!line || (end && line > end))
        return -1;
    q = strchr(line, 'L');
    while (q && q[1] != '"')
        q = strchr(q + 1, 'L');
    if (!q)
        return -1;
    for (q += 2; *q && *q != '"' && *q != '\n'; q++)
        if (*q == '|')
            n++;
    return n;
}

static void test_rc(void)
{
    static const PackedList lists[] = {
        { "IDS_CAL_WEEKDAYS", 7 },  { "IDS_CAL_MONTHS", 12 }, { "IDS_CAL_STEMS", 10 },
        { "IDS_CAL_BRANCHES", 12 }, { "IDS_CAL_TERMS", 24 },  { "IDS_CAL_HOLIDAYS", 23 },
    };
    static const char *const langs[] = { "LANG_ENGLISH, SUBLANG_ENGLISH_US",
                                         "LANG_VIETNAMESE, SUBLANG_VIETNAMESE_VIETNAM" };
    FILE *f = fopen(CAL_TEST_RC, "rb");
    char *buf;
    long size;
    size_t i, j;

    CHECK(f != NULL);
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        CHECK(0);
        fclose(f);
        free(buf);
        return;
    }
    buf[size] = '\0';
    fclose(f);

    for (j = 0; j < sizeof(langs) / sizeof(langs[0]); j++) {
        /* Skip to the section whose STRINGTABLE holds the Cal block. */
        const char *p = buf;
        const char *sec = NULL;
        while ((p = strstr(p, langs[j])) != NULL) {
            const char *next = strstr(p + 1, "\nLANGUAGE ");
            const char *hit = strstr(p, "IDS_CAL_WEEKDAYS");
            if (hit && (!next || hit < next)) {
                sec = p;
                break;
            }
            p++;
        }
        CHECK(sec != NULL);
        if (!sec)
            continue;
        for (i = 0; i < sizeof(lists) / sizeof(lists[0]); i++) {
            int n = rc_list_count(sec, langs[j], lists[i].name);
            if (n != lists[i].count)
                fprintf(stderr, "%s [%s]: %d entries, expected %d\n", lists[i].name, langs[j], n,
                        lists[i].count);
            CHECK(n == lists[i].count);
        }
    }
    free(buf);
}

static void test_fit_utf16(void)
{
    static const uint16_t word[] = { 'a', 'b', 'c', 'd', 'e', ' ', 'f', 'g', 'h' };
    static const uint16_t lines[] = { 'a', 'b', 'c', 'd', '\n', 'e', 'f', 'g' };
    static const uint16_t pair[] = { 'a', 'b', 'c', 'd', 'e', 0xD83C, 0xDF19, 'x' };
    static const uint16_t solid[] = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h' };

    CHECK(cal_text_fit_utf16(word, 9, 0) == 0);
    CHECK(cal_text_fit_utf16(word, 9, 10) == 9);  /* fits with its NUL */
    CHECK(cal_text_fit_utf16(word, 9, 9) == 5);   /* cut at the space, not mid-word */
    CHECK(cal_text_fit_utf16(lines, 8, 7) == 4);  /* cut at the line break */
    CHECK(cal_text_fit_utf16(pair, 8, 7) == 5);   /* never half a surrogate pair */
    CHECK(cal_text_fit_utf16(pair, 8, 8) == 7);   /* the whole pair fits */
    CHECK(cal_text_fit_utf16(solid, 8, 5) == 4);  /* no break: hard cut */
    CHECK(cal_text_fit_utf16(word, 9, 1) == 0);
}

int main(void)
{
    test_format();
    test_status();
    test_icon();
    test_list();
    test_rc();
    test_fit_utf16();
    return g_test_failures ? 1 : 0;
}
