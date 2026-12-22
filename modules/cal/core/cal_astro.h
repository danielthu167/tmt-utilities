// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* Low-accuracy astronomy for the Vietnamese lunar calendar (the Vietnamese method): new moons
 * from a truncated lunation series with a legacy Delta T polynomial, and the sun's longitude from
 * a short series. Accurate to about a minute for new moons and 0.01 degree for the sun within
 * 1900-2100, which is what the published Vietnamese calendar uses. */
#ifndef TMT_CAL_ASTRO_H
#define TMT_CAL_ASTRO_H

#ifdef __cplusplus
extern "C" {
#endif

/* Every civil day boundary of the calendar is at UTC+7 (Vietnam), whatever the user's zone. */
#define CAL_TZ_HOURS 7.0

/* Julian Date (UT) of the new moon of lunation k; k = 0 is the new moon near 1900-01-01. */
double cal_new_moon_ut(long k);

/* Geometric (true) longitude of the sun in degrees [0, 360) at jd_ut; apparent != 0 applies the
 * aberration and nutation correction (true - 0.00569 - 0.00478 sin(Omega)) used for solar terms. */
double cal_sun_longitude(double jd_ut, int apparent);

/* JDN of the UTC+7 civil day holding the instant jd_ut; -1 when jd_ut is NaN or not within
 * +-1e9 days. */
long cal_civil_day(double jd_ut);

#ifdef __cplusplus
}
#endif

#endif
