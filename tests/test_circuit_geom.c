// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "circuit_geom.h"
#include "test_util.h"

#include <math.h>

static int near(float a, float b)
{
    return fabsf(a - b) < 0.01f;
}

/* Distance from point p to the infinite line through a-b. */
static float line_dist(CircuitPoint p, CircuitPoint a, CircuitPoint b)
{
    float dx = b.x - a.x, dy = b.y - a.y;
    return fabsf((p.x - a.x) * dy - (p.y - a.y) * dx) / sqrtf(dx * dx + dy * dy);
}

static float cross(CircuitPoint o, CircuitPoint a, CircuitPoint b)
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

/* Proper or touching intersection of segments p1-p2 and q1-q2. */
static int segments_meet(CircuitPoint p1, CircuitPoint p2, CircuitPoint q1, CircuitPoint q2)
{
    float d1 = cross(q1, q2, p1), d2 = cross(q1, q2, p2), d3 = cross(p1, p2, q1), d4 = cross(p1, p2, q2);
    if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0)))
        return 1;
    return 0;
}

static void check_no_crossings(const CircuitLayout *layout, float w, float h)
{
    CircuitPoint a[CIRCUIT_MAX_POINTS], b[CIRCUIT_MAX_POINTS];
    for (size_t i = 0; i < layout->bus_count; i++)
        for (size_t j = i + 1; j < layout->bus_count; j++)
            for (int li = 0; li < layout->buses[i].lanes; li++)
                for (int lj = 0; lj < layout->buses[j].lanes; lj++) {
                    const CircuitBus *bi = &layout->buses[i], *bj = &layout->buses[j];
                    CHECK(circuit_bus_lane(bi, li, w, h, layout->mirror, a) == 0);
                    CHECK(circuit_bus_lane(bj, lj, w, h, layout->mirror, b) == 0);
                    for (size_t s = 0; s + 1 < bi->count; s++)
                        for (size_t t = 0; t + 1 < bj->count; t++)
                            if (segments_meet(a[s], a[s + 1], b[t], b[t + 1])) {
                                fprintf(stderr, "crossing %.0fx%.0f: bus %zu lane %d seg %zu / bus %zu lane %d seg %zu\n",
                                        (double)w, (double)h, i, li, s, j, lj, t);
                                CHECK(0);
                            }
                }
}

int main(void)
{
    /* 0/45/90° rule. */
    CircuitPoint ok[] = {{0, 0}, {10, 0}, {20, 10}, {20, 30}, {10, 40}};
    CircuitPoint bad[] = {{0, 0}, {10, 0}, {20, 6}};
    CHECK(circuit_route_is_orthogonal45(ok, 5) == 1);
    CHECK(circuit_route_is_orthogonal45(bad, 3) == 0);
    CHECK(circuit_route_is_orthogonal45(ok, 1) == 0);
    CHECK(circuit_route_is_orthogonal45(NULL, 3) == 0);

    /* Anchors on a 400×300 canvas (y down), and the horizontal mirror. */
    CircuitPoint p = {10, 20};
    CircuitPoint r = circuit_resolve(CIRCUIT_ANCHOR_TL, p, 400, 300, 0);
    CHECK(near(r.x, 10) && near(r.y, 20));
    r = circuit_resolve(CIRCUIT_ANCHOR_TR, (CircuitPoint){-10, 20}, 400, 300, 0);
    CHECK(near(r.x, 390) && near(r.y, 20));
    r = circuit_resolve(CIRCUIT_ANCHOR_BL, (CircuitPoint){10, -20}, 400, 300, 0);
    CHECK(near(r.x, 10) && near(r.y, 280));
    r = circuit_resolve(CIRCUIT_ANCHOR_BR, (CircuitPoint){-10, -20}, 400, 300, 0);
    CHECK(near(r.x, 390) && near(r.y, 280));
    r = circuit_resolve(CIRCUIT_ANCHOR_TL, p, 400, 300, 1);
    CHECK(near(r.x, 390) && near(r.y, 20));

    /* Offset lanes stay parallel and |offset| away on every segment, through 45° chamfers. */
    CircuitPoint lane[5];
    for (int k = -2; k <= 2; k++) {
        float off = 7.0f * (float)k;
        CHECK(circuit_offset_lane(ok, 5, off, lane) == 0);
        for (int s = 0; s < 4; s++) {
            float dx = ok[s + 1].x - ok[s].x, dy = ok[s + 1].y - ok[s].y;
            float lx = lane[s + 1].x - lane[s].x, ly = lane[s + 1].y - lane[s].y;
            CHECK(fabsf(dx * ly - dy * lx) < 0.01f);    /* parallel */
            CHECK(dx * lx + dy * ly >= 0);              /* same direction */
            CHECK(near(line_dist(lane[s], ok[s], ok[s + 1]), fabsf(off)));
        }
    }
    CHECK(circuit_offset_lane(ok, 1, 1, lane) == -1);
    CHECK(circuit_offset_lane(NULL, 5, 1, lane) == -1);

    /* Length and position along the polyline. */
    CircuitPoint l[] = {{0, 0}, {30, 0}, {30, 40}};
    CHECK(near(circuit_length(l, 3), 70));
    r = circuit_point_at(l, 3, 0);
    CHECK(near(r.x, 0) && near(r.y, 0));
    r = circuit_point_at(l, 3, 50);
    CHECK(near(r.x, 30) && near(r.y, 20));
    r = circuit_point_at(l, 3, 500);
    CHECK(near(r.x, 30) && near(r.y, 40));
    r = circuit_point_at(l, 3, -5);
    CHECK(near(r.x, 0) && near(r.y, 0));

    /* Layouts: every product has one; routes follow the rules; no crossings at min and large size. */
    const char *ids[] = {"hub", "pulse", "clip", "snap", "rec", "mic", "cam", "wave", "sweep", "x", NULL};
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; i++) {
        const CircuitLayout *layout = circuit_layout_for(ids[i]);
        CHECK(layout != NULL);
        if (!layout)
            continue;
        CHECK(layout->bus_count > 0 && layout->chip_count > 0);
        for (size_t b = 0; b < layout->bus_count; b++) {
            const CircuitBus *bus = &layout->buses[b];
            CHECK(bus->count >= 2 && bus->count <= CIRCUIT_MAX_POINTS);
            CHECK(circuit_route_is_orthogonal45(bus->route, bus->count));
            CHECK(bus->lanes >= 1 && bus->pitch > 0 && bus->width > 0);
        }
        check_no_crossings(layout, 560, 360);
        check_no_crossings(layout, 1200, 800);
    }
    CHECK(circuit_layout_for("pulse")->mirror != circuit_layout_for("mic")->mirror);
    CHECK(circuit_bus_lane(&circuit_layout_for("hub")->buses[0], 99, 560, 360, 0, lane) == -1);

    return TEST_RESULT();
}
