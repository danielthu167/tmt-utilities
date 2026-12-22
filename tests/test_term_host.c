// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "term_host.h"
#include "test_util.h"

#include <string.h>

static void make_host(TermHost *h, const char *id, TermAuth auth, const char *jump_id)
{
    memset(h, 0, sizeof(*h));
    strcpy(h->id, id);
    strcpy(h->label, "My Box");
    strcpy(h->group, "Work");
    strcpy(h->host, "example.com");
    strcpy(h->user, "alice");
    h->port = 22;
    h->auth = auth;
    if (auth == TERM_AUTH_KEY) {
        strcpy(h->key_path, "/Users/alice/.ssh/id_ed25519");
    }
    strcpy(h->jump_id, jump_id);
}

static void test_round_trip(void)
{
    TermHost hosts[3];
    make_host(&hosts[0], "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");
    make_host(&hosts[1], "222222222222222222222222222222222222", TERM_AUTH_KEY, "111111111111111111111111111111111111");
    make_host(&hosts[2], "333333333333333333333333333333333333", TERM_AUTH_AGENT, "");

    unsigned char buf[4096];
    size_t written = term_host_encode(hosts, 3, buf, sizeof(buf));
    CHECK(written > 0);

    TermHost decoded[3];
    int n = term_host_decode(buf, written, decoded, 3);
    CHECK(n == 3);
    for (int i = 0; i < 3; i++) {
        CHECK_STR(decoded[i].id, hosts[i].id);
        CHECK_STR(decoded[i].label, hosts[i].label);
        CHECK_STR(decoded[i].group, hosts[i].group);
        CHECK_STR(decoded[i].host, hosts[i].host);
        CHECK_STR(decoded[i].user, hosts[i].user);
        CHECK(decoded[i].port == hosts[i].port);
        CHECK(decoded[i].auth == hosts[i].auth);
        CHECK_STR(decoded[i].key_path, hosts[i].key_path);
        CHECK_STR(decoded[i].jump_id, hosts[i].jump_id);
    }
}

static void test_bad_magic(void)
{
    unsigned char buf[] = { 'X', 'X', 'X', 'X', 0, 0, 0, 0 };
    TermHost decoded[1];
    CHECK(term_host_decode(buf, sizeof(buf), decoded, 1) == -1);
}

static void test_truncation(void)
{
    TermHost hosts[1];
    make_host(&hosts[0], "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");

    unsigned char buf[4096];
    size_t written = term_host_encode(hosts, 1, buf, sizeof(buf));
    CHECK(written > 0);

    TermHost decoded[1];
    for (size_t truncated = 0; truncated < written; truncated++) {
        CHECK(term_host_decode(buf, truncated, decoded, 1) == -1);
    }
    /* Full buffer decodes fine. */
    CHECK(term_host_decode(buf, written, decoded, 1) == 1);
    /* Trailing byte after the last host is rejected. */
    unsigned char extra[4097];
    memcpy(extra, buf, written);
    extra[written] = 0;
    CHECK(term_host_decode(extra, written + 1, decoded, 1) == -1);
}

static void test_count_over_max(void)
{
    TermHost hosts[2];
    make_host(&hosts[0], "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");
    make_host(&hosts[1], "222222222222222222222222222222222222", TERM_AUTH_PASSWORD, "");

    unsigned char buf[4096];
    size_t written = term_host_encode(hosts, 2, buf, sizeof(buf));
    CHECK(written > 0);

    TermHost decoded[1];
    CHECK(term_host_decode(buf, written, decoded, 1) == -1);
}

static void test_encode_too_small(void)
{
    TermHost hosts[1];
    make_host(&hosts[0], "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");

    unsigned char buf[4];
    CHECK(term_host_encode(hosts, 1, buf, sizeof(buf)) == 0);
}

static void test_encode_invalid_host(void)
{
    TermHost hosts[1];
    make_host(&hosts[0], "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");
    hosts[0].port = 0;

    unsigned char buf[4096];
    CHECK(term_host_encode(hosts, 1, buf, sizeof(buf)) == 0);
}

static void test_valid(void)
{
    TermHost h;
    make_host(&h, "111111111111111111111111111111111111", TERM_AUTH_PASSWORD, "");
    CHECK(term_host_valid(&h) == 1);

    /* port 0 */
    TermHost bad_port = h;
    bad_port.port = 0;
    CHECK(term_host_valid(&bad_port) == 0);

    /* port too large */
    TermHost bad_port2 = h;
    bad_port2.port = 65536;
    CHECK(term_host_valid(&bad_port2) == 0);

    /* leading '-' in host */
    TermHost bad_host = h;
    strcpy(bad_host.host, "-oProxy");
    CHECK(term_host_valid(&bad_host) == 0);

    /* whitespace in user */
    TermHost bad_user = h;
    strcpy(bad_user.user, "a b");
    CHECK(term_host_valid(&bad_user) == 0);

    /* empty host */
    TermHost empty_host = h;
    empty_host.host[0] = '\0';
    CHECK(term_host_valid(&empty_host) == 0);

    /* empty user is allowed */
    TermHost empty_user = h;
    empty_user.user[0] = '\0';
    CHECK(term_host_valid(&empty_user) == 1);

    /* empty label is allowed */
    TermHost empty_label = h;
    empty_label.label[0] = '\0';
    CHECK(term_host_valid(&empty_label) == 1);

    /* empty id */
    TermHost empty_id = h;
    empty_id.id[0] = '\0';
    CHECK(term_host_valid(&empty_id) == 0);

    /* id not 36 chars */
    TermHost short_id = h;
    strcpy(short_id.id, "1234");
    CHECK(term_host_valid(&short_id) == 0);

    /* leading '-' in id */
    TermHost bad_id = h;
    strcpy(bad_id.id, "-11111111111111111111111111111111111");
    CHECK(term_host_valid(&bad_id) == 0);

    /* key auth with empty key_path */
    TermHost bad_key = h;
    bad_key.auth = TERM_AUTH_KEY;
    bad_key.key_path[0] = '\0';
    CHECK(term_host_valid(&bad_key) == 0);

    /* key auth with key_path set */
    TermHost good_key = h;
    good_key.auth = TERM_AUTH_KEY;
    strcpy(good_key.key_path, "/tmp/id_rsa");
    CHECK(term_host_valid(&good_key) == 1);

    /* control char in host */
    TermHost ctrl_host = h;
    ctrl_host.host[0] = '\t';
    ctrl_host.host[1] = '\0';
    CHECK(term_host_valid(&ctrl_host) == 0);

    /* invalid auth value */
    TermHost bad_auth = h;
    bad_auth.auth = (TermAuth)99;
    CHECK(term_host_valid(&bad_auth) == 0);

    /* jump_id: leading '-' */
    TermHost bad_jump_dash = h;
    strcpy(bad_jump_dash.jump_id, "-oProxyCommand=evil");
    CHECK(term_host_valid(&bad_jump_dash) == 0);

    /* jump_id: wrong length (35 chars) */
    TermHost bad_jump_len = h;
    strcpy(bad_jump_len.jump_id, "11111111111111111111111111111111111");
    CHECK(term_host_valid(&bad_jump_len) == 0);

    /* jump_id: embedded space */
    TermHost bad_jump_space = h;
    strcpy(bad_jump_space.jump_id, "111111111111111111 11111111111111111");
    CHECK(term_host_valid(&bad_jump_space) == 0);

    /* jump_id: self-reference */
    TermHost bad_jump_self = h;
    strcpy(bad_jump_self.jump_id, h.id);
    CHECK(term_host_valid(&bad_jump_self) == 0);

    /* jump_id: valid, distinct 36-char value is accepted */
    TermHost good_jump = h;
    strcpy(good_jump.jump_id, "999999999999999999999999999999999999");
    CHECK(term_host_valid(&good_jump) == 1);
}

int main(void)
{
    test_round_trip();
    test_bad_magic();
    test_truncation();
    test_count_over_max();
    test_encode_too_small();
    test_encode_invalid_host();
    test_valid();
    return TEST_RESULT();
}
