// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "whoami.h"
#include "test_util.h"

static int parse(const char *json, PulseWhoami *out)
{
    return pulse_whoami_parse(json, strlen(json), out);
}

static void test_full(void)
{
    PulseWhoami w;
    char text[200];
    const char *json = " { \"ip\" : \"203.0.113.7\", \"extra\": [1, {\"a\": null}, \"x\"],\n"
                       "  \"geo\": { \"countryCode\": \"vn\", \"lat\": 21.03, \"city\": \"H\\u00e0 N\\u1ed9i\","
                       " \"asName\": \"Example \\\"ISP\\\"\", \"nested\": {\"city\": \"no\"} } } ";
    CHECK(parse(json, &w) == 0);
    CHECK_STR(w.ip, "203.0.113.7");
    CHECK_STR(w.country, "VN");
    CHECK_STR(w.city, "H\xC3\xA0 N\xE1\xBB\x99i");
    CHECK_STR(w.isp, "Example \"ISP\"");
    pulse_whoami_location(&w, text, sizeof(text));
    CHECK_STR(text, "H\xC3\xA0 N\xE1\xBB\x99i, VN \xC2\xB7 Example \"ISP\"");
}

static void test_geo_optional(void)
{
    PulseWhoami w;
    char text[64];
    CHECK(parse("{\"ip\":\"2001:db8::1\",\"geo\":null}", &w) == 0);
    CHECK_STR(w.ip, "2001:db8::1");
    CHECK_STR(w.country, "");
    pulse_whoami_location(&w, text, sizeof(text));
    CHECK_STR(text, "");
    CHECK(parse("{\"geo\":{\"city\":\"Hue\"},\"ip\":\"198.51.100.1\"}", &w) == 0);
    pulse_whoami_location(&w, text, sizeof(text));
    CHECK_STR(text, "Hue");
    CHECK(parse("{\"ip\":\"198.51.100.1\",\"geo\":{\"countryCode\":\"USA\",\"asName\":\"Net\"}}", &w) == 0);
    CHECK_STR(w.country, "");   /* not alpha-2 */
    pulse_whoami_location(&w, text, sizeof(text));
    CHECK_STR(text, "Net");
    CHECK(parse("{\"ip\":\"198.51.100.1\",\"geo\":{\"countryCode\":\"DE\"}}", &w) == 0);
    pulse_whoami_location(&w, text, sizeof(text));
    CHECK_STR(text, "DE");
    /* Members of the wrong type are skipped, not fatal. */
    CHECK(parse("{\"ip\":\"198.51.100.1\",\"geo\":{\"city\":5,\"asName\":[\"x\"]}}", &w) == 0);
    CHECK_STR(w.city, "");
    CHECK_STR(w.isp, "");
}

static void test_rejects(void)
{
    PulseWhoami w;
    size_t i;

    CHECK(parse("", &w) == -1);
    CHECK(parse("[]", &w) == -1);
    CHECK(parse("{}", &w) == -1);                                  /* no ip */
    CHECK(parse("{\"ip\":\"\"}", &w) == -1);
    CHECK(parse("{\"ip\":7}", &w) == -1);
    CHECK(parse("{\"ip\":\"<b>1.2.3.4</b>\"}", &w) == -1);           /* not an address */
    CHECK(parse("{\"ip\":\"1.2.3.4\"", &w) == -1);                   /* unterminated */
    CHECK(parse("{\"ip\":\"1.2.3.4\"} trailing", &w) == -1);
    CHECK(parse("{\"ip\":\"1.2.3.4\",}", &w) == -1);
    CHECK(parse("{\"ip\":\"1.2.3.4\",\"x\":\"\\q\"}", &w) == -1);    /* bad escape */
    CHECK(parse("{\"ip\":\"1.2.3.4\",\"x\":\"\\ud800\"}", &w) == -1); /* lone surrogate */
    CHECK(parse("{\"ip\":\"1.2.3.4\",\"x\":\"\xFF\"}", &w) == -1);   /* invalid UTF-8 */
    CHECK(w.ip[0] == '\0');
    CHECK(pulse_whoami_parse(NULL, 4, &w) == -1);
    CHECK(pulse_whoami_parse("{}", 2, NULL) == -1);

    /* Nesting deeper than the limit is refused rather than recursed into. */
    {
        char json[160];
        size_t n = (size_t)snprintf(json, sizeof(json), "{\"ip\":\"1.2.3.4\",\"x\":");
        for (i = 0; i < 40; i++)
            json[n++] = '[';
        for (i = 0; i < 40; i++)
            json[n++] = ']';
        json[n++] = '}';
        json[n] = '\0';
        CHECK(parse(json, &w) == -1);
        /* The same shape within the limit is fine. */
        CHECK(parse("{\"ip\":\"1.2.3.4\",\"x\":[[[[]]]]}", &w) == 0);
    }
}

static void test_truncation_and_controls(void)
{
    PulseWhoami w;
    char json[400];
    char city[201];
    size_t i;

    /* 100 two-byte characters: cut on a character boundary inside city[64]. */
    for (i = 0; i < 100; i++) {
        city[2 * i] = '\xC3';
        city[2 * i + 1] = '\xA9';
    }
    city[200] = '\0';
    snprintf(json, sizeof(json), "{\"ip\":\"1.2.3.4\",\"geo\":{\"city\":\"%s\"}}", city);
    CHECK(parse(json, &w) == 0);
    CHECK(strlen(w.city) == 62);
    CHECK((unsigned char)w.city[61] == 0xA9);

    CHECK(parse("{\"ip\":\"1.2.3.4\",\"geo\":{\"city\":\"a\\nb\\u0007c\"}}", &w) == 0);
    CHECK_STR(w.city, "a b c");
    /* Surrogate pair -> one 4-byte sequence. */
    CHECK(parse("{\"ip\":\"1.2.3.4\",\"geo\":{\"city\":\"\\ud83d\\ude00\"}}", &w) == 0);
    CHECK_STR(w.city, "\xF0\x9F\x98\x80");
}

static void test_cache(void)
{
    CHECK(pulse_whoami_cache_fresh(1000, 1000));
    CHECK(pulse_whoami_cache_fresh(1000, 1000 + 299999));
    CHECK(!pulse_whoami_cache_fresh(1000, 1000 + 300000));
    CHECK(!pulse_whoami_cache_fresh(2000, 1000));   /* clock went backwards: refetch */
}

int main(void)
{
    test_full();
    test_geo_optional();
    test_rejects();
    test_truncation_and_controls();
    test_cache();
    return TEST_RESULT();
}
