// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "wave_beat.h"

#include <math.h>
#include <string.h>

#define BASS_BANDS 16u            /* lowest bands count double: kicks carry the beat */
#define THRESHOLD_SIGMA 1.5f
#define FLUX_FLOOR 0.05f          /* ignores tiny flutter on near-silent input */
#define REFRACTORY_MS 250.0
#define MIN_IOI_MS 300.0f         /* 200 BPM */
#define MAX_IOI_MS 1000.0f        /* 60 BPM */
#define DROP_GAP_MS 2000.0        /* a gap this long is a pause, not an interval */
#define EXPIRE_MS 4000.0
#define MIN_IOIS 4u
#define STABLE_IOIS 6u            /* intervals needed before the tempo counts as stable */
#define STABLE_SPREAD 0.12f       /* max-min interval spread, as a fraction of the median */
#define ENERGY_SMOOTH 0.1f
#define WARMUP_WINDOWS 8u         /* no onsets until the threshold has some history */
#define IDLE_ENERGY_HALF_MS 500.0f

void wave_beat_init(WaveBeat *b)
{
    memset(b, 0, sizeof(*b));
    b->last_onset_ms = -1.0;
}

/* A gap past the expiry is a pause: the tempo, its intervals and the bar count start over.
 * Same strict comparison as wave_beat_bpm. */
static void expire_if_paused(WaveBeat *b)
{
    if (b->last_onset_ms >= 0.0 && b->now_ms - b->last_onset_ms > EXPIRE_MS) {
        b->ioi_count = 0;
        b->ioi_pos = 0;
        b->onset_count = 0;
    }
}

static void sort_iois(const WaveBeat *b, float sorted[WAVE_BEAT_IOI])
{
    unsigned i, j, n = b->ioi_count;
    memcpy(sorted, b->ioi_ms, n * sizeof(float));
    for (i = 1; i < n; i++) {   /* insertion sort, n <= 16 */
        float v = sorted[i];
        for (j = i; j > 0 && sorted[j - 1] > v; j--)
            sorted[j] = sorted[j - 1];
        sorted[j] = v;
    }
}

static void record_interval(WaveBeat *b, float ioi)
{
    while (ioi < MIN_IOI_MS)
        ioi *= 2.0f;
    while (ioi > MAX_IOI_MS)
        ioi *= 0.5f;
    b->ioi_ms[b->ioi_pos] = ioi;
    b->ioi_pos = (b->ioi_pos + 1) % WAVE_BEAT_IOI;
    if (b->ioi_count < WAVE_BEAT_IOI)
        b->ioi_count++;
}

int wave_beat_push(WaveBeat *b, const float env[WAVE_SPECTRUM_BANDS], float window_ms)
{
    float flux = 0.0f, level = 0.0f, mean = 0.0f, var = 0.0f, threshold;
    unsigned i, n = b->flux_count;
    int onset = 0;

    b->now_ms += window_ms > 0.0f ? window_ms : 0.0f;
    expire_if_paused(b);

    for (i = 0; i < WAVE_SPECTRUM_BANDS; i++) {
        float rise = env[i] - b->prev[i];
        if (rise > 0.0f)
            flux += i < BASS_BANDS ? 2.0f * rise : rise;
        level += env[i];
        b->prev[i] = env[i];
    }
    level /= (float)WAVE_SPECTRUM_BANDS;
    b->energy += (level - b->energy) * ENERGY_SMOOTH;

    for (i = 0; i < n; i++)
        mean += b->flux[i];
    if (n)
        mean /= (float)n;
    for (i = 0; i < n; i++)
        var += (b->flux[i] - mean) * (b->flux[i] - mean);
    if (n)
        var /= (float)n;
    threshold = mean + THRESHOLD_SIGMA * sqrtf(var) + FLUX_FLOOR;

    if (n >= WARMUP_WINDOWS && flux > threshold
        && (b->last_onset_ms < 0.0 || b->now_ms - b->last_onset_ms >= REFRACTORY_MS)) {
        unsigned bpm = wave_beat_bpm(b);
        if (b->last_onset_ms >= 0.0) {
            double gap = b->now_ms - b->last_onset_ms;
            if (gap < DROP_GAP_MS)
                record_interval(b, (float)gap);
        }
        if (!b->onset_count || !bpm) {
            b->onset_count++;
            b->anchor_ms = b->now_ms;
        } else {
            /* Beats since the clock anchor: skipped kicks still count, so the bar position
             * keeps up; an off-beat hit (under half a beat from the anchor) is ignored. */
            double beats = (b->now_ms - b->anchor_ms) * (double)bpm / 60000.0;
            if (beats >= 0.5) {
                b->onset_count += (unsigned)lround(beats);
                b->anchor_ms = b->now_ms;
            }
        }
        b->last_onset_ms = b->now_ms;
        b->strength = 1.0f - threshold / flux;   /* 0 at the threshold, -> 1 far above it */
        onset = 1;
    }

    b->flux[b->flux_pos] = flux;
    b->flux_pos = (b->flux_pos + 1) % WAVE_BEAT_HISTORY;
    if (b->flux_count < WAVE_BEAT_HISTORY)
        b->flux_count++;
    return onset;
}

void wave_beat_idle(WaveBeat *b, float ms)
{
    if (ms <= 0.0f)
        return;
    b->now_ms += ms;
    b->energy *= powf(0.5f, ms / IDLE_ENERGY_HALF_MS);   /* fades out over silence */
    expire_if_paused(b);
}

unsigned wave_beat_bpm(const WaveBeat *b)
{
    float sorted[WAVE_BEAT_IOI], sum = 0.0f;
    unsigned i, n = b->ioi_count, lo, hi;

    if (n < MIN_IOIS || b->last_onset_ms < 0.0 || b->now_ms - b->last_onset_ms > EXPIRE_MS)
        return 0;
    sort_iois(b, sorted);
    /* Mean of the middle half: robust to stray onsets, yet averages out window quantization. */
    lo = n / 4;
    hi = n - n / 4;
    for (i = lo; i < hi; i++)
        sum += sorted[i];
    return (unsigned)lroundf(60000.0f / (sum / (float)(hi - lo)));
}

float wave_beat_energy(const WaveBeat *b) { return b->energy; }
float wave_beat_strength(const WaveBeat *b) { return b->strength; }

unsigned wave_beat_phase(const WaveBeat *b)
{
    unsigned bpm = wave_beat_bpm(b);
    double since;
    unsigned beats;

    if (!b->onset_count || !bpm)
        return 0;
    /* Beat clock: keeps stepping at the tempo between detected onsets (a weak or missing
     * kick never stalls it); each onset re-anchors it. */
    since = b->now_ms - b->anchor_ms;
    beats = since > 0.0 ? (unsigned)(since * (double)bpm / 60000.0) : 0u;
    return (b->onset_count - 1 + beats) % 4u;
}

int wave_beat_stable(const WaveBeat *b)
{
    float sorted[WAVE_BEAT_IOI], median;
    unsigned n = b->ioi_count;

    if (n < STABLE_IOIS || !wave_beat_bpm(b))
        return 0;
    sort_iois(b, sorted);
    median = n % 2 ? sorted[n / 2] : 0.5f * (sorted[n / 2 - 1] + sorted[n / 2]);
    return sorted[n - 1] - sorted[0] <= STABLE_SPREAD * median;
}
