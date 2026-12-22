// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "circuit_geom.h"

#include <math.h>
#include <string.h>

/* Hand-routed from the approved mockup. Offsets in px from the anchor corner. */
static const CircuitPoint k_bus_main[] = {
    {-120, -48}, {-200, -48}, {-260, -108}, {-260, -200}, {-230, -230}, {-230, -250}};
static const CircuitPoint k_bus_edge[] = {{-38, 120}, {-38, 90}, {-80, 48}, {-80, -10}};
static const CircuitPoint k_bus_left[] = {{40, 10}, {40, -60}, {90, -110}, {180, -110}, {210, -140}, {210, -190}};
static const CircuitPoint k_bus_header[] = {{230, 60}, {300, 60}, {340, 20}, {340, -10}};
static const CircuitPoint k_rail[] = {{80, -14}, {220, -14}, {240, -34}, {260, -34}};

#define ROUTE(r) (r), sizeof(r) / sizeof((r)[0])

static const CircuitBus k_buses[] = {
    {CIRCUIT_ANCHOR_BR, ROUTE(k_bus_main), 8, 5.0f, 1.3f, CIRCUIT_END_VIA},
    {CIRCUIT_ANCHOR_TR, ROUTE(k_bus_edge), 6, 6.0f, 1.2f, CIRCUIT_END_DOT},
    {CIRCUIT_ANCHOR_BL, ROUTE(k_bus_left), 5, 7.0f, 1.2f, CIRCUIT_END_VIA},
    {CIRCUIT_ANCHOR_TL, ROUTE(k_bus_header), 3, 6.0f, 1.1f, CIRCUIT_END_DOT},
    {CIRCUIT_ANCHOR_BL, ROUTE(k_rail), 1, 1.0f, 3.2f, CIRCUIT_END_DOT},  /* power rail */
};

static const CircuitChip k_chips[] = {
    {CIRCUIT_ANCHOR_BR, -120, -70, 70, 44},
    {CIRCUIT_ANCHOR_TR, -60, 120, 44, 60},
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const CircuitLayout k_layout = {k_buses, COUNT(k_buses), k_chips, COUNT(k_chips), 0};
static const CircuitLayout k_layout_mirrored = {k_buses, COUNT(k_buses), k_chips, COUNT(k_chips), 1};

int circuit_route_is_orthogonal45(const CircuitPoint *p, size_t n)
{
    if (!p || n < 2)
        return 0;
    for (size_t i = 0; i + 1 < n; i++) {
        float dx = fabsf(p[i + 1].x - p[i].x), dy = fabsf(p[i + 1].y - p[i].y);
        if (dx < 0.01f && dy < 0.01f)
            return 0;
        if (dx >= 0.01f && dy >= 0.01f && fabsf(dx - dy) >= 0.01f)
            return 0;
    }
    return 1;
}

CircuitPoint circuit_resolve(CircuitAnchor a, CircuitPoint p, float w, float h, int mirror)
{
    CircuitPoint r = p;
    if (a == CIRCUIT_ANCHOR_TR || a == CIRCUIT_ANCHOR_BR)
        r.x = w + p.x;
    if (a == CIRCUIT_ANCHOR_BL || a == CIRCUIT_ANCHOR_BR)
        r.y = h + p.y;
    if (mirror)
        r.x = w - r.x;
    return r;
}

/* Unit left-hand normal of segment a→b. */
static CircuitPoint normal(CircuitPoint a, CircuitPoint b)
{
    float dx = b.x - a.x, dy = b.y - a.y, len = sqrtf(dx * dx + dy * dy);
    CircuitPoint n = {0, 0};
    if (len > 0) {
        n.x = -dy / len;
        n.y = dx / len;
    }
    return n;
}

int circuit_offset_lane(const CircuitPoint *p, size_t n, float offset, CircuitPoint *out)
{
    if (!p || !out || n < 2)
        return -1;
    for (size_t i = 0; i < n; i++) {
        CircuitPoint n1 = i > 0 ? normal(p[i - 1], p[i]) : normal(p[0], p[1]);
        CircuitPoint n2 = i + 1 < n ? normal(p[i], p[i + 1]) : n1;
        float mx = n1.x + n2.x, my = n1.y + n2.y, ml = sqrtf(mx * mx + my * my);
        if (ml < 1e-6f) {  /* reversal: not produced by valid routes */
            mx = n1.x;
            my = n1.y;
            ml = 1;
        }
        mx /= ml;
        my /= ml;
        float k = offset / (mx * n1.x + my * n1.y);
        out[i].x = p[i].x + mx * k;
        out[i].y = p[i].y + my * k;
    }
    return 0;
}

int circuit_bus_lane(const CircuitBus *b, int lane, float w, float h, int mirror, CircuitPoint *out)
{
    if (!b || !out || lane < 0 || lane >= b->lanes || b->count < 2 || b->count > CIRCUIT_MAX_POINTS)
        return -1;
    CircuitPoint centre[CIRCUIT_MAX_POINTS];
    for (size_t i = 0; i < b->count; i++)
        centre[i] = circuit_resolve(b->anchor, b->route[i], w, h, mirror);
    float offset = ((float)lane - (float)(b->lanes - 1) / 2.0f) * b->pitch;
    return circuit_offset_lane(centre, b->count, offset, out);
}

float circuit_length(const CircuitPoint *p, size_t n)
{
    float len = 0;
    for (size_t i = 0; p && i + 1 < n; i++)
        len += hypotf(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
    return len;
}

CircuitPoint circuit_point_at(const CircuitPoint *p, size_t n, float d)
{
    CircuitPoint none = {0, 0};
    if (!p || n == 0)
        return none;
    if (d <= 0 || n == 1)
        return p[0];
    for (size_t i = 0; i + 1 < n; i++) {
        float seg = hypotf(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
        if (d <= seg && seg > 0) {
            float t = d / seg;
            CircuitPoint r = {p[i].x + (p[i + 1].x - p[i].x) * t, p[i].y + (p[i + 1].y - p[i].y) * t};
            return r;
        }
        d -= seg;
    }
    return p[n - 1];
}

const CircuitLayout *circuit_layout_for(const char *product_id)
{
    /* Capture apps draw the circuit mirrored, so neighbouring app windows do not look identical. */
    static const char *const mirrored[] = {"pulse", "clip", "snap", "rec"};
    for (size_t i = 0; product_id && i < COUNT(mirrored); i++)
        if (strcmp(product_id, mirrored[i]) == 0)
            return &k_layout_mirrored;
    return &k_layout;
}
