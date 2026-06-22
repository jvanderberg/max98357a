/*
 * synth.h - compact, FIXED-POINT chiptune synth for the MAX98357A demos.
 *
 * The RP2040 (Cortex-M0+) has NO hardware float, so the per-sample audio loop
 * is pure integer math, modelled directly on the pico-gamer engine:
 *   - uint32_t phase accumulator, phaseStep = hz << 32 / sample_rate, wraps free
 *   - oscillators read the top bits of the phase (Q16), output int16
 *   - uint16_t envelope with integer per-sample rates
 *   - integer LFSR noise, integer triangle LFO for vibrato
 *
 * Floating point appears ONLY at note-setup and once-per-block (to turn a
 * frequency + detune/vibrato in cents into a phaseStep) - never per sample.
 * That mirrors how pico-gamer uses powf only in midiToHz()/applyCents().
 *
 * The public config fields (env in seconds, gain/duty 0..1, freq in Hz, cents)
 * are floats for convenience; they are converted to fixed-point when a note is
 * triggered. Single-header, C and C++ safe.
 */
#ifndef SYNTH_H
#define SYNTH_H

#include <stdint.h>
#include <stddef.h>
#include <math.h>      /* exp2f - setup/per-block only, not per sample */

#ifndef SYNTH_SAMPLE_RATE
#define SYNTH_SAMPLE_RATE 44100
#endif

#ifndef SYNTH_VOICES
#define SYNTH_VOICES 6
#endif

typedef enum {
    SYNTH_SQUARE = 0,
    SYNTH_SAW,
    SYNTH_TRIANGLE,
    SYNTH_SINE,      /* real sine via a 256-entry table (per-sample lookup) */
    SYNTH_NOISE
} synth_wave_t;

typedef struct {
    float attack;    /* seconds */
    float decay;     /* seconds */
    float sustain;   /* level 0..1 */
    float release;   /* seconds */
} synth_env_t;

typedef enum {
    SYNTH_IDLE = 0,
    SYNTH_ATTACK,
    SYNTH_DECAY,
    SYNTH_SUSTAIN,
    SYNTH_RELEASE
} synth_stage_t;

typedef struct {
    /* ---- public config (floats; consumed at note-on / per-block) ---- */
    synth_wave_t wave;
    synth_env_t  env;
    float        gain;            /* 0..1 */
    float        duty;            /* square duty 0..1 */
    float        freq;            /* base note, Hz */
    float        detune_cents;    /* constant ensemble offset */
    float        vib_depth_cents; /* vibrato depth */
    float        vib_rate;        /* vibrato LFO frequency, Hz */

    /* ---- fixed-point runtime ---- */
    synth_stage_t stage;
    uint32_t     phase, phase_step;
    uint16_t     pulse_width;     /* duty in 0..65535 */
    uint16_t     env_level;       /* 0..65535 */
    uint16_t     attack_r, decay_r, sustain_l, release_r;
    uint16_t     gain_q;          /* Q8: 0..256 */
    uint16_t     lfsr;
    int16_t      noise_out;
    uint32_t     vib_phase;       /* LFO accumulator */
} synth_voice_t;

typedef struct {
    synth_voice_t voice[SYNTH_VOICES];
} synth_t;

/* ---- helpers (float, setup-time only) ------------------------------- */

static inline float synth_note_freq(int midi) {
    return 440.0f * exp2f((float)(midi - 69) / 12.0f);
}

static inline uint32_t synth__hz_to_step(float hz) {
    if (hz < 0.0f) hz = 0.0f;
    /* phaseStep = hz * 2^32 / sample_rate */
    return (uint32_t)((double)hz * 4294967296.0 / (double)SYNTH_SAMPLE_RATE);
}

static inline uint16_t synth__sec_to_rate(float sec) {
    if (sec <= 0.0f) return 65535;
    float r = 65535.0f / (sec * (float)SYNTH_SAMPLE_RATE);
    if (r >= 65535.0f) return 65535;
    if (r < 1.0f) return 1;
    return (uint16_t)r;
}

/* integer triangle LFO, full uint32 phase -> approx -65534..65534 */
static inline int32_t synth__tri_lfo(uint32_t phase) {
    uint32_t p = phase >> 16;            /* 0..65535 */
    if (p < 16384u)  return (int32_t)(p << 1);
    if (p < 49152u)  return 65534 - (int32_t)(p << 1);
    return (int32_t)(p << 1) - 131070;
}

/* 256-entry int16 sine table, filled ONCE (sinf at startup, not per sample) -
 * gives SYNTH_SINE a real sine via a per-sample table lookup. */
static int16_t synth__sine_lut[256];
static int     synth__sine_ready = 0;
static inline void synth__init_sine(void) {
    if (synth__sine_ready) return;
    for (int i = 0; i < 256; ++i)
        synth__sine_lut[i] = (int16_t)(32767.0f * sinf(2.0f * 3.14159265358979f
                                                       * (float)i / 256.0f));
    synth__sine_ready = 1;
}

static inline void synth_init(synth_t *s) {
    synth__init_sine();
    for (int i = 0; i < SYNTH_VOICES; ++i) {
        synth_voice_t *v = &s->voice[i];
        v->wave  = SYNTH_SQUARE;
        v->env.attack  = 0.005f;
        v->env.decay   = 0.08f;
        v->env.sustain = 0.6f;
        v->env.release = 0.15f;
        v->gain  = 1.0f / (float)SYNTH_VOICES;
        v->duty  = 0.5f;
        v->freq  = 440.0f;
        v->detune_cents = 0.0f;
        v->vib_depth_cents = 0.0f;
        v->vib_rate = 5.0f;

        v->stage = SYNTH_IDLE;
        v->phase = 0; v->phase_step = 0;
        v->pulse_width = 32768;
        v->env_level = 0;
        v->attack_r = v->decay_r = v->release_r = 1;
        v->sustain_l = 39321;     /* ~0.6 */
        v->gain_q = (uint16_t)(v->gain * 256.0f);
        v->lfsr  = (uint16_t)(0x7FFFu ^ (uint16_t)i);
        v->noise_out = 0;
        v->vib_phase = 0;
    }
}

/* Trigger a voice: convert the float config to fixed-point, start the env. */
static inline void synth_note_on(synth_voice_t *v, float freq,
                                 synth_wave_t wave) {
    v->wave  = wave;
    v->freq  = freq;
    v->phase = 0;
    v->phase_step = synth__hz_to_step(freq);
    v->pulse_width = (uint16_t)(v->duty * 65535.0f);
    v->attack_r  = synth__sec_to_rate(v->env.attack);
    v->decay_r   = synth__sec_to_rate(v->env.decay);
    v->release_r = synth__sec_to_rate(v->env.release);
    v->sustain_l = (uint16_t)(v->env.sustain * 65535.0f);
    v->gain_q    = (uint16_t)(v->gain * 256.0f);
    v->env_level = 0;
    v->stage = SYNTH_ATTACK;
    if (wave == SYNTH_NOISE) { v->lfsr = 0x7FFFu; v->noise_out = 0; }
}

static inline void synth_note_off(synth_voice_t *v) {
    if (v->stage != SYNTH_IDLE) v->stage = SYNTH_RELEASE;
}

/* ---- per-sample DSP: PURE INTEGER ----------------------------------- */

static inline int16_t synth__osc(const synth_voice_t *v) {
    uint16_t p = (uint16_t)(v->phase >> 16);
    switch (v->wave) {
        case SYNTH_SQUARE: return p < v->pulse_width ? 32767 : -32768;
        case SYNTH_SAW:    return (int16_t)((int32_t)p - 32768);
        case SYNTH_TRIANGLE: {
            int32_t tri = p < 32768u ? ((int32_t)p << 1) - 32768
                                     : 98303 - ((int32_t)p << 1);
            return (int16_t)tri;
        }
        case SYNTH_SINE:   return synth__sine_lut[v->phase >> 24];  /* table lookup */
        case SYNTH_NOISE:  return v->noise_out;
    }
    return 0;
}

static inline void synth__advance_phase(synth_voice_t *v) {
    uint32_t prev = v->phase;
    v->phase += v->phase_step;
    if (v->phase < prev && v->wave == SYNTH_NOISE) {   /* on wrap */
        uint16_t bit = v->lfsr & 1u;
        v->lfsr >>= 1u;
        if (bit) v->lfsr ^= 0xB400u;
        v->noise_out = (int16_t)(((int32_t)v->lfsr - 16384) << 1);
    }
}

static inline uint16_t synth__advance_env(synth_voice_t *v) {
    switch (v->stage) {
        case SYNTH_ATTACK: {
            uint32_t next = (uint32_t)v->env_level + v->attack_r;
            if (next >= 65535u) { v->env_level = 65535; v->stage = SYNTH_DECAY; }
            else v->env_level = (uint16_t)next;
            break;
        }
        case SYNTH_DECAY:
            if (v->env_level <= v->sustain_l) {
                v->env_level = v->sustain_l; v->stage = SYNTH_SUSTAIN;
            } else {
                uint16_t d = v->decay_r > v->env_level ? v->env_level : v->decay_r;
                v->env_level -= d;
                if (v->env_level <= v->sustain_l) {
                    v->env_level = v->sustain_l; v->stage = SYNTH_SUSTAIN;
                }
            }
            break;
        case SYNTH_SUSTAIN: break;
        case SYNTH_RELEASE:
            if (v->env_level <= v->release_r) { v->env_level = 0; v->stage = SYNTH_IDLE; }
            else v->env_level -= v->release_r;
            break;
        default: v->env_level = 0; break;
    }
    return v->env_level;
}

/*
 * Render `frames` interleaved stereo int16 samples. Per-block (cheap, once per
 * voice) the effective frequency is recomputed from freq + detune + vibrato;
 * the inner per-sample loop is integer-only.
 */
static inline void synth_render(synth_t *s, int16_t *out, size_t frames) {
    uint32_t vib_step[SYNTH_VOICES];
    for (int vi = 0; vi < SYNTH_VOICES; ++vi) {
        synth_voice_t *v = &s->voice[vi];
        if (v->stage == SYNTH_IDLE) { vib_step[vi] = 0; continue; }
        float lfo   = (float)synth__tri_lfo(v->vib_phase) * (1.0f / 65534.0f);
        float cents = v->detune_cents + v->vib_depth_cents * lfo;   /* -1..1 */
        float eff   = v->freq * exp2f(cents * (1.0f / 1200.0f));
        v->phase_step = synth__hz_to_step(eff);
        vib_step[vi] = synth__hz_to_step(v->vib_rate);  /* reuse: hz->step */
    }

    for (size_t i = 0; i < frames; ++i) {
        int32_t mixed = 0;
        for (int vi = 0; vi < SYNTH_VOICES; ++vi) {
            synth_voice_t *v = &s->voice[vi];
            if (v->stage == SYNTH_IDLE) continue;
            int16_t  osc = synth__osc(v);
            uint16_t env = synth__advance_env(v);
            synth__advance_phase(v);
            int32_t smp = ((int32_t)osc * (int32_t)env) >> 16;  /* apply env */
            smp = (smp * (int32_t)v->gain_q) >> 8;              /* apply gain */
            mixed += smp;
        }
        /* advance vibrato LFO once per frame (cheap integer add) */
        for (int vi = 0; vi < SYNTH_VOICES; ++vi)
            s->voice[vi].vib_phase += vib_step[vi];

        if (mixed >  32767) mixed =  32767;
        if (mixed < -32768) mixed = -32768;
        out[2 * i + 0] = (int16_t)mixed;
        out[2 * i + 1] = (int16_t)mixed;
    }
}

#endif /* SYNTH_H */
