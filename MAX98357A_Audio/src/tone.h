/*
 * tone.h - minimal, FIXED-POINT tone generator for the MAX98357A demos.
 *
 * Like synth.h, the per-sample loop is pure integer (uint32 phase accumulator,
 * int16 output) so it runs on the RP2040's FPU-less M0+. The sine wave uses a
 * 256-entry table filled ONCE on first use (sinf at startup, never per sample);
 * the square wave needs no table at all.
 *
 * Define TONE_SAMPLE_RATE before including to match your I2S clock.
 */
#ifndef TONE_H
#define TONE_H

#include <stdint.h>
#include <stddef.h>
#include <math.h>      /* sinf - one-time table init only */

#ifndef TONE_SAMPLE_RATE
#define TONE_SAMPLE_RATE 44100
#endif

/* 256-entry signed 16-bit sine, indexed by the top 8 bits of the phase. */
static int16_t tone__sine_lut[256];
static int     tone__sine_ready = 0;

static inline void tone__init_sine(void) {
    if (tone__sine_ready) return;
    for (int i = 0; i < 256; ++i)
        tone__sine_lut[i] = (int16_t)(32767.0f * sinf(2.0f * 3.14159265358979f
                                                       * (float)i / 256.0f));
    tone__sine_ready = 1;
}

static inline uint32_t tone__hz_to_step(float hz) {
    return (uint32_t)((double)hz * 4294967296.0 / (double)TONE_SAMPLE_RATE);
}

/*
 * Fill `frames` interleaved stereo samples (2 * int16 each) with a tone.
 *
 *   out        - buffer of at least frames*2 int16 samples
 *   frames     - number of stereo frames to write
 *   freq       - tone frequency in Hz (440.0f == concert A)
 *   amplitude  - 0.0 .. 1.0 (converted to a Q8 gain once, not per sample)
 *   phase      - uint32 phase accumulator carried between calls (init to 0)
 *   square     - 0 => sine (table), non-zero => square (scope-friendly)
 */
static inline void tone_render(int16_t *out, size_t frames, float freq,
                               float amplitude, uint32_t *phase, int square) {
    if (!square) tone__init_sine();
    const uint32_t step = tone__hz_to_step(freq);
    const int32_t  gain = (int32_t)(amplitude * 256.0f);   /* Q8 */
    uint32_t p = *phase;
    for (size_t i = 0; i < frames; ++i) {
        int32_t s = square ? ((p & 0x80000000u) ? 32767 : -32768)
                           : tone__sine_lut[p >> 24];
        int16_t v = (int16_t)((s * gain) >> 8);
        out[2 * i + 0] = v;  /* left  */
        out[2 * i + 1] = v;  /* right */
        p += step;
    }
    *phase = p;
}

#endif /* TONE_H */
