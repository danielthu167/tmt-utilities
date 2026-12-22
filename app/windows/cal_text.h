// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Cal tray text (UTF-8). Portable C with no <windows.h> so it is unit tested
 * on every OS. Labels and templates come from the UI string table; numbers
 * from cal-core.
 */
#ifndef TMT_CAL_TEXT_H
#define TMT_CAL_TEXT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CAL_TEXT_MAX 128

/* cal.statusFormat values. */
#define CAL_STATUS_BOTH 0  /* "Wed 30/9 · 20/8 L" */
#define CAL_STATUS_LUNAR 1 /* "20/8 L" */
#define CAL_STATUS_SOLAR 2 /* "Wed 30/9" */
#define CAL_STATUS_ICON 3  /* no text */

/* Copies the Nth (0-based) entry of a '|'-separated list into out. Returns
 * its length, or -1 (out emptied) when the list has no such entry. Truncates
 * on a UTF-8 boundary. */
int cal_text_list_item(const char *list, int index, char *out, size_t out_size);

/* Number of entries in a '|'-separated list (0 for NULL or empty). */
int cal_text_list_count(const char *list);

/* Fills a template with positional arguments: %1$d / %2$ls (also %N$s) take
 * ints[N-1] / strs[N-1]; "%%" is a percent sign. Returns the length. */
size_t cal_text_format(char *out, size_t out_size, const char *tmpl, const int *ints,
                       size_t n_ints, const char *const *strs, size_t n_strs);

/* Status text of a day as the macOS menu bar shows it: the solar part
 * (solar_tmpl with weekday, day, month), the lunar part (lunar_tmpl with day,
 * month; NULL when the day has no lunar date), joined per format, then hhmm
 * appended when non-empty. Returns 0 and an empty string for CAL_STATUS_ICON;
 * out of range formats act as CAL_STATUS_BOTH. */
size_t cal_text_status(char *out, size_t out_size, int format, const char *solar_tmpl,
                       const char *weekday, int solar_day, int solar_month,
                       const char *lunar_tmpl, int lunar_day, int lunar_month, const char *hhmm);

/* Capacity of the two cal_text_icon texts: a day or month number and the NUL. */
#define CAL_ICON_TEXT_MAX 4
/* Smallest icon (pixels) that has room for the month under the day. */
#define CAL_ICON_MONTH_MIN_PX 24

/* What the tray icon shows for a day, mapped from cal.statusFormat (the tray
 * has no text area, so the number is drawn into the icon):
 *   CAL_STATUS_BOTH  the lunar day, and the lunar month under it when the icon
 *                    is at least CAL_ICON_MONTH_MIN_PX pixels;
 *   CAL_STATUS_LUNAR the lunar day;
 *   CAL_STATUS_SOLAR the solar day;
 *   CAL_STATUS_ICON  nothing: the app icon.
 * A day without a lunar date (have_lunar == 0) shows the solar day; formats
 * out of range act as CAL_STATUS_BOTH. day and month (CAL_ICON_TEXT_MAX bytes
 * each) receive decimal digits, month empty when not shown. Returns 1 when
 * there is a number to draw, 0 (both emptied) for the app icon or when the
 * day to show is not 1..31. */
int cal_text_icon(int format, int solar_day, int have_lunar, int lunar_day, int lunar_month,
                  int icon_px, char *day, char *month);

/* How many UTF-16 units of s[0..len) to keep so they fit in a buffer of
 * capacity units including the NUL: len when it fits; otherwise the cut never
 * splits a surrogate pair and, when a space or line break lies in the last
 * half, falls on it (trailing spaces and line breaks dropped). 0 for
 * capacity 0. */
size_t cal_text_fit_utf16(const uint16_t *s, size_t len, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
