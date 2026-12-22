// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Audio timeline for a recording: every source (system audio, microphone) queues its packets
 * at the position they were captured, and the mixer reads one stereo 16-bit stream from all
 * of them, with silence wherever a source delivered nothing. Positions are frames at
 * REC_AUDIO_RATE since the recording started. No allocation, no clock, no OS types.
 */
#ifndef TMT_REC_AUDIO_H
#define TMT_REC_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REC_AUDIO_RATE 48000u
#define REC_AUDIO_CHANNELS 2u
/* A packet this far (frames) from where the queue ends is a gap or an overlap, not jitter. */
#define REC_AUDIO_SLACK_FRAMES 960u

typedef struct {
    int16_t *data;       /* capacity * REC_AUDIO_CHANNELS samples, owned by the caller */
    uint32_t capacity;   /* frames */
    uint32_t head;       /* index of the first queued frame */
    uint32_t count;      /* queued frames */
    uint64_t base;       /* timeline position of the first queued frame (of the end when empty) */
} RecAudioFifo;

void rec_audio_fifo_init(RecAudioFifo *f, int16_t *storage, uint32_t capacity_frames);

/* Timeline position just after the last queued frame. */
uint64_t rec_audio_fifo_end(const RecAudioFifo *f);

/* Queues n interleaved stereo frames captured at timeline position pos (may be negative:
 * captured before the recording started; that part is dropped). frames == NULL queues
 * silence. A packet later than the queue's end leaves a silent gap (behind queued frames only
 * when it is more than REC_AUDIO_SLACK_FRAMES late: less is clock jitter and is appended); one
 * that overlaps what is queued by more than the slack loses the overlapping part. Returns the
 * frames of the packet that were kept. */
uint32_t rec_audio_fifo_push(RecAudioFifo *f, const int16_t *frames, uint32_t n, int64_t pos);

/* Writes timeline frames [pos, pos + n) to out (n * REC_AUDIO_CHANNELS samples): the
 * saturated sum of every source, silence where none has data. Consumes what it reads and
 * drops queued frames older than pos. */
void rec_audio_mix(RecAudioFifo *const *sources, size_t count, uint64_t pos, int16_t *out, uint32_t n);

/* ticks of a clock running at ticks_per_second -> frames at REC_AUDIO_RATE, without
 * overflowing for any recording length. 0 when ticks_per_second <= 0. */
int64_t rec_audio_frames_from_ticks(int64_t ticks, int64_t ticks_per_second);

#ifdef __cplusplus
}
#endif

#endif
