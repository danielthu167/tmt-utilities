// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "rec_audio.h"

#include <string.h>

void rec_audio_fifo_init(RecAudioFifo *f, int16_t *storage, uint32_t capacity_frames)
{
    if (!f)
        return;
    f->data = storage;
    f->capacity = storage ? capacity_frames : 0;
    f->head = 0;
    f->count = 0;
    f->base = 0;
}

uint64_t rec_audio_fifo_end(const RecAudioFifo *f)
{
    return f ? f->base + f->count : 0;
}

/* Appends n frames (silence when src is NULL); the caller has checked the free space. */
static void fifo_append(RecAudioFifo *f, const int16_t *src, uint32_t n)
{
    uint32_t tail = (f->head + f->count) % f->capacity;
    uint32_t first = f->capacity - tail;
    if (first > n)
        first = n;
    if (src) {
        memcpy(f->data + (size_t)tail * REC_AUDIO_CHANNELS, src, (size_t)first * REC_AUDIO_CHANNELS * sizeof(int16_t));
        memcpy(f->data, src + (size_t)first * REC_AUDIO_CHANNELS,
               (size_t)(n - first) * REC_AUDIO_CHANNELS * sizeof(int16_t));
    } else {
        memset(f->data + (size_t)tail * REC_AUDIO_CHANNELS, 0, (size_t)first * REC_AUDIO_CHANNELS * sizeof(int16_t));
        memset(f->data, 0, (size_t)(n - first) * REC_AUDIO_CHANNELS * sizeof(int16_t));
    }
    f->count += n;
}

static void fifo_drop(RecAudioFifo *f, uint32_t n)
{
    f->head = (f->head + n) % f->capacity;
    f->count -= n;
    f->base += n;
}

uint32_t rec_audio_fifo_push(RecAudioFifo *f, const int16_t *frames, uint32_t n, int64_t pos)
{
    uint64_t end, at;
    uint32_t space;
    if (!f || !f->data || f->capacity == 0 || n == 0)
        return 0;
    if (pos < 0) {   /* captured before the recording started */
        uint64_t early = (uint64_t)(-(pos + 1)) + 1u;
        if (early >= n)
            return 0;
        if (frames)
            frames += (size_t)early * REC_AUDIO_CHANNELS;
        n -= (uint32_t)early;
        pos = 0;
    }
    at = (uint64_t)pos;
    end = f->base + f->count;
    if (at > end + REC_AUDIO_SLACK_FRAMES || (f->count == 0 && at > end)) {
        /* The source was silent (or late) for a while: keep the gap on the timeline. */
        uint64_t gap = at - end;
        if (f->count == 0 || gap > (uint64_t)(f->capacity - f->count)) {
            f->head = 0;
            f->count = 0;
            f->base = at;
        } else {
            fifo_append(f, NULL, (uint32_t)gap);
        }
    } else if (at + REC_AUDIO_SLACK_FRAMES < end) {
        /* Overlaps what is already queued: resynchronise by dropping the overlap. */
        uint64_t overlap = end - at;
        if (overlap >= n)
            return 0;
        if (frames)
            frames += (size_t)overlap * REC_AUDIO_CHANNELS;
        n -= (uint32_t)overlap;
    }
    space = f->capacity - f->count;
    if (n > space)
        n = space;   /* the reader stalled for longer than the queue holds */
    if (n)
        fifo_append(f, frames, n);
    return n;
}

static int16_t saturate(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

void rec_audio_mix(RecAudioFifo *const *sources, size_t count, uint64_t pos, int16_t *out, uint32_t n)
{
    size_t s;
    if (!out || n == 0)
        return;
    memset(out, 0, (size_t)n * REC_AUDIO_CHANNELS * sizeof(int16_t));
    for (s = 0; sources && s < count; s++) {
        RecAudioFifo *f = sources[s];
        uint64_t offset;
        uint32_t take, i;
        if (!f || !f->data || f->capacity == 0)
            continue;
        if (f->count && f->base < pos) {   /* too late to be heard */
            uint64_t old = pos - f->base;
            fifo_drop(f, old > f->count ? f->count : (uint32_t)old);
        }
        if (f->count == 0 || f->base < pos || f->base >= pos + n)
            continue;
        offset = f->base - pos;
        take = n - (uint32_t)offset;
        if (take > f->count)
            take = f->count;
        for (i = 0; i < take; i++) {
            const int16_t *in = f->data + (size_t)((f->head + i) % f->capacity) * REC_AUDIO_CHANNELS;
            int16_t *to = out + ((size_t)offset + i) * REC_AUDIO_CHANNELS;
            to[0] = saturate((int32_t)to[0] + in[0]);
            to[1] = saturate((int32_t)to[1] + in[1]);
        }
        fifo_drop(f, take);
    }
}

int64_t rec_audio_frames_from_ticks(int64_t ticks, int64_t ticks_per_second)
{
    int64_t whole, rest;
    if (ticks_per_second <= 0)
        return 0;
    whole = ticks / ticks_per_second;
    rest = ticks % ticks_per_second;
    /* rest * rate stays far below 2^63 for any real clock frequency (< 2^40 ticks/s). */
    return whole * (int64_t)REC_AUDIO_RATE + rest * (int64_t)REC_AUDIO_RATE / ticks_per_second;
}
