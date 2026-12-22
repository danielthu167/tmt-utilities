// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "cal_text.h"

#include <string.h>

/* Copies at most out_size - 1 bytes of src[0..len) without splitting a UTF-8 sequence. */
static size_t copy_utf8(char *out, size_t out_size, const char *src, size_t len)
{
    size_t n = len < out_size - 1 ? len : out_size - 1;
    if (n < len)
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80)
            n--;
    memcpy(out, src, n);
    out[n] = '\0';
    return n;
}

static const char *list_find(const char *list, int index, size_t *len)
{
    const char *p = list;
    int i;
    for (i = 0; i < index; i++) {
        p = strchr(p, '|');
        if (!p)
            return NULL;
        p++;
    }
    {
        const char *e = strchr(p, '|');
        *len = e ? (size_t)(e - p) : strlen(p);
    }
    return p;
}

int cal_text_list_item(const char *list, int index, char *out, size_t out_size)
{
    const char *p;
    size_t len = 0;
    if (!out || out_size == 0)
        return -1;
    out[0] = '\0';
    if (!list || index < 0 || !(p = list_find(list, index, &len)))
        return -1;
    return (int)copy_utf8(out, out_size, p, len);
}

int cal_text_list_count(const char *list)
{
    int n = 1;
    if (!list || !*list)
        return 0;
    for (; *list; list++)
        if (*list == '|')
            n++;
    return n;
}

typedef struct {
    char *out;
    size_t size, len;
    unsigned char first_dropped;
} Sink;

static void put(Sink *s, char c)
{
    if (s->len + 1 < s->size)
        s->out[s->len] = c;
    else if (s->len + 1 == s->size)
        s->first_dropped = (unsigned char)c;
    s->len++;
}

static void put_str(Sink *s, const char *str)
{
    for (; str && *str; str++)
        put(s, *str);
}

static void put_int(Sink *s, int v)
{
    char buf[16];
    int n = 0;
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    do {
        buf[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u);
    if (v < 0)
        put(s, '-');
    while (n)
        put(s, buf[--n]);
}

static size_t finish(Sink *s)
{
    if (s->size) {
        size_t end = s->len < s->size ? s->len : s->size - 1;
        if (s->len >= s->size && (s->first_dropped & 0xC0) == 0x80)
            while (end > 0) { /* drop the cut sequence: continuation bytes, then its lead */
                unsigned char c = (unsigned char)s->out[--end];
                if ((c & 0xC0) != 0x80)
                    break;
            }
        s->out[end] = '\0';
    }
    return s->len;
}

size_t cal_text_format(char *out, size_t out_size, const char *tmpl, const int *ints,
                       size_t n_ints, const char *const *strs, size_t n_strs)
{
    Sink s = { out, out_size, 0, 0 };
    const char *p = tmpl;
    if (!out || out_size == 0)
        return 0;
    while (p && *p) {
        if (*p != '%') {
            put(&s, *p++);
            continue;
        }
        if (p[1] == '%') {
            put(&s, '%');
            p += 2;
            continue;
        }
        {
            const char *q = p + 1;
            size_t n = 0;
            while (*q >= '0' && *q <= '9')
                n = n * 10 + (size_t)(*q++ - '0');
            if (q > p + 1 && *q == '$' && n >= 1) {
                q++;
                if (q[0] == 'd') {
                    if (ints && n <= n_ints)
                        put_int(&s, ints[n - 1]);
                    p = q + 1;
                    continue;
                }
                if (q[0] == 'l' && q[1] == 's') {
                    q++;
                }
                if (q[0] == 's' || q[0] == 'S') {
                    if (strs && n <= n_strs)
                        put_str(&s, strs[n - 1]);
                    p = q + 1;
                    continue;
                }
            }
        }
        put(&s, *p++);
    }
    return finish(&s);
}

size_t cal_text_status(char *out, size_t out_size, int format, const char *solar_tmpl,
                       const char *weekday, int solar_day, int solar_month,
                       const char *lunar_tmpl, int lunar_day, int lunar_month, const char *hhmm)
{
    char solar[CAL_TEXT_MAX], lunar[CAL_TEXT_MAX], text[CAL_TEXT_MAX * 3];
    int sints[3] = { 0, solar_day, solar_month };
    const char *sstrs[1];
    int lints[2];
    int have_lunar = lunar_tmpl != NULL;

    if (!out || out_size == 0)
        return 0;
    out[0] = '\0';
    if (format == CAL_STATUS_ICON)
        return 0;
    if (format < CAL_STATUS_BOTH || format > CAL_STATUS_ICON)
        format = CAL_STATUS_BOTH;

    sstrs[0] = weekday ? weekday : "";
    cal_text_format(solar, sizeof(solar), solar_tmpl, sints, 3, sstrs, 1);
    lunar[0] = '\0';
    lints[0] = lunar_day;
    lints[1] = lunar_month;
    if (have_lunar)
        cal_text_format(lunar, sizeof(lunar), lunar_tmpl, lints, 2, NULL, 0);

    if (format == CAL_STATUS_SOLAR || !have_lunar)
        strcpy(text, solar);
    else if (format == CAL_STATUS_LUNAR)
        strcpy(text, lunar);
    else {
        strcpy(text, solar);
        strcat(text, " \xC2\xB7 ");
        strcat(text, lunar);
    }
    if (hhmm && *hhmm) {
        strcat(text, " ");
        strcat(text, hhmm);
    }
    {
        return copy_utf8(out, out_size, text, strlen(text));
    }
}

static int is_break_unit(uint16_t c)
{
    return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

size_t cal_text_fit_utf16(const uint16_t *s, size_t len, size_t capacity)
{
    size_t keep, i;
    if (capacity == 0)
        return 0;
    if (len < capacity)
        return len;
    keep = capacity - 1;
    if (keep > 0 && s[keep - 1] >= 0xD800 && s[keep - 1] <= 0xDBFF)
        keep--; /* a high surrogate whose low half would be cut off */
    for (i = keep; i > keep / 2; i--) {
        if (is_break_unit(s[i])) {
            keep = i;
            break;
        }
    }
    while (keep > 0 && is_break_unit(s[keep - 1]))
        keep--;
    return keep;
}

/* A number 1..99 as decimal digits. */
static void icon_number(char *out, int value)
{
    size_t n = 0;
    if (value >= 10)
        out[n++] = (char)('0' + value / 10);
    out[n++] = (char)('0' + value % 10);
    out[n] = '\0';
}

int cal_text_icon(int format, int solar_day, int have_lunar, int lunar_day, int lunar_month,
                  int icon_px, char *day, char *month)
{
    int shown, lunar;

    if (!day || !month)
        return 0;
    day[0] = '\0';
    month[0] = '\0';
    if (format == CAL_STATUS_ICON)
        return 0;
    if (format < CAL_STATUS_BOTH || format > CAL_STATUS_ICON)
        format = CAL_STATUS_BOTH;
    lunar = have_lunar && format != CAL_STATUS_SOLAR;
    shown = lunar ? lunar_day : solar_day;
    if (shown < 1 || shown > 31)
        return 0;
    icon_number(day, shown);
    if (lunar && format == CAL_STATUS_BOTH && icon_px >= CAL_ICON_MONTH_MIN_PX && lunar_month >= 1 &&
        lunar_month <= 12)
        icon_number(month, lunar_month);
    return 1;
}
