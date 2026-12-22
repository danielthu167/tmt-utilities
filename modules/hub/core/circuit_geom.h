// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#ifndef CIRCUIT_GEOM_H
#define CIRCUIT_GEOM_H

/* Geometry of the "Circuit Navy" window background: PCB-style buses of parallel traces with
 * 0°/45°/90° segments and chamfered corners, anchored to window corners so any window size keeps
 * the rules. Platform-neutral (y grows downwards); the app layer draws it. */

#include <stddef.h>

#define CIRCUIT_MAX_POINTS 8

typedef struct CircuitPoint {
    float x, y;
} CircuitPoint;

typedef enum CircuitAnchor {
    CIRCUIT_ANCHOR_TL,
    CIRCUIT_ANCHOR_TR,
    CIRCUIT_ANCHOR_BL,
    CIRCUIT_ANCHOR_BR
} CircuitAnchor;

typedef enum CircuitEnd {
    CIRCUIT_END_VIA,  /* ring with a hole */
    CIRCUIT_END_DOT   /* filled pad */
} CircuitEnd;

typedef struct CircuitBus {
    CircuitAnchor anchor;          /* route points are px offsets from this corner */
    const CircuitPoint *route;     /* centre line of the bus */
    size_t count;                  /* 2..CIRCUIT_MAX_POINTS */
    int lanes;                     /* parallel traces */
    float pitch;                   /* px between lane centres */
    float width;                   /* trace width, px */
    CircuitEnd end;
} CircuitBus;

typedef struct CircuitChip {
    CircuitAnchor anchor;
    float x, y, w, h;              /* top-left offset from the anchor, size */
} CircuitChip;

typedef struct CircuitLayout {
    const CircuitBus *buses;
    size_t bus_count;
    const CircuitChip *chips;
    size_t chip_count;
    int mirror;                    /* 1: drawn mirrored left-right */
} CircuitLayout;

/* 1 when p has at least 2 points and every segment is 0°, 45° or 90°, else 0. */
int circuit_route_is_orthogonal45(const CircuitPoint *p, size_t n);

/* Point p anchored at corner a of a w×h canvas; mirror flips it left-right. */
CircuitPoint circuit_resolve(CircuitAnchor a, CircuitPoint p, float w, float h, int mirror);

/* The polyline `offset` px beside p (miter offset: every segment parallel to its original and
 * |offset| away, also through chamfers). Writes n points to out. Returns 0, or -1 on bad args. */
int circuit_offset_lane(const CircuitPoint *p, size_t n, float offset, CircuitPoint *out);

/* Resolved points of lane `lane` of bus b on a w×h canvas into out (b->count points).
 * Returns 0, or -1 on bad args. */
int circuit_bus_lane(const CircuitBus *b, int lane, float w, float h, int mirror, CircuitPoint *out);

float circuit_length(const CircuitPoint *p, size_t n);

/* Point at distance d along the polyline, clamped to its ends. */
CircuitPoint circuit_point_at(const CircuitPoint *p, size_t n, float d);

/* Layout for a product id ("hub", "pulse", …); NULL or unknown gives the Hub's. Never NULL. */
const CircuitLayout *circuit_layout_for(const char *product_id);

#endif
