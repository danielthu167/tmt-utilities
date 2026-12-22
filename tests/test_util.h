// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef TMT_TEST_UTIL_H
#define TMT_TEST_UTIL_H

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_test_failures = 0;

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        g_test_failures++; \
    } \
} while (0)

#define CHECK_STR(actual, expected) do { \
    if (strcmp((actual), (expected)) != 0) { \
        fprintf(stderr, "%s:%d: expected \"%s\", got \"%s\"\n", __FILE__, __LINE__, (expected), (actual)); \
        g_test_failures++; \
    } \
} while (0)

#define CHECK_NEAR(actual, expected, eps) do { \
    if (fabs((double)(actual) - (double)(expected)) > (eps)) { \
        fprintf(stderr, "%s:%d: expected %f, got %f\n", __FILE__, __LINE__, (double)(expected), (double)(actual)); \
        g_test_failures++; \
    } \
} while (0)

#define TEST_RESULT() (g_test_failures == 0 ? 0 : 1)

#endif
