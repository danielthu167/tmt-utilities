// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Fixed-size real FFT + log-frequency band magnitudes for the Wave spectrum
 * visualizer. Neutral C99: no OS headers, no allocation (all tables are
 * static, sized for the one fixed WAVE_FFT_SIZE). Safe to call from the main
 * thread only (unlike wave_bins.c, this is not run on the audio thread: the
 * app layer drains raw samples from the ring first, then calls this).
 */
#ifndef TMT_WAVE_FFT_H
#define TMT_WAVE_FFT_H

#ifdef __cplusplus
extern "C" {
#endif

#define WAVE_FFT_SIZE 1024u          /* fixed transform length; power of two */
#define WAVE_SPECTRUM_BANDS 48u      /* log-spaced bands, ~40 Hz - 16 kHz */
#define WAVE_SPECTRUM_FLOOR_DB (-70.0f)
#define WAVE_SPECTRUM_DECAY_PER_MS 0.0025f   /* full scale falls in ~400 ms: beats read as bumps, no flicker */
#define WAVE_SPECTRUM_RANGE_DB 40.0f         /* auto-gain window below the recent reference level */
#define WAVE_SPECTRUM_REF_MIN_DB (-40.0f)    /* reference never drops below: very faint input stays low */
#define WAVE_SPECTRUM_REF_FALL_DB_PER_MS 0.005f   /* reference relaxes ~20 dB over 4 s */

typedef struct {
    float envelope[WAVE_SPECTRUM_BANDS];   /* 0..1 */
    float ref_db;                          /* auto-gain reference: loudest recent band, slowly falling */
} WaveSpectrum;

void wave_fft_init(void);   /* precomputes the twiddle/bit-reversal tables once; idempotent */
void wave_spectrum_init(WaveSpectrum *s);
/* samples: exactly WAVE_FFT_SIZE consecutive mono samples (caller drains the ring into a
 * WAVE_FFT_SIZE-sized buffer before calling). sample_rate: device rate, same fallback rule as
 * wave_reducer_init (< 16000, > 384000 or non-finite -> 48000). */
void wave_spectrum_tick(WaveSpectrum *s, const float *samples, double sample_rate, unsigned elapsed_ms);
void wave_spectrum_heights(const WaveSpectrum *s, unsigned max_height, unsigned char out[WAVE_SPECTRUM_BANDS]);

#ifdef __cplusplus
}
#endif

#endif
