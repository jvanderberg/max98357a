/*
 * song_player.h - tiny multi-track sequencer (pure C, no hardware deps).
 *
 * Plays the 4-voice arrangement in song.h on the synth in the MAX98357A_Audio library and
 * pushes rendered stereo blocks to a caller-supplied sink. The firmware
 * (02_synth.ino) and the host preview renderer both include this, so what you
 * audition is exactly what the chip plays.
 *
 * Four real string parts from the score -> four synth voices:
 *   Violins 1  square    (melody)
 *   Violins 2  triangle  (inner harmony / unison doubling at the open)
 *   Violas     triangle  (alto line, an octave under)
 *   Basses     triangle  (bass, two octaves under)
 */
#ifndef SONG_PLAYER_H
#define SONG_PLAYER_H

#include <stddef.h>
#include <synth.h>
#include "song.h"

typedef void (*song_sink)(const int16_t *stereo, size_t frames, void *ctx);

typedef struct {
    const SongNote *steps;
    int   len;
    int   voice;
    int   octave;        /* semitone transpose */
    synth_wave_t wave;
    synth_env_t  env;
    float gain;
    float duty;
    float detune;     /* ensemble detune, cents */
    float vib_depth;  /* vibrato depth, cents */
    float vib_rate;   /* vibrato rate, Hz */
    /* runtime */
    int   idx;
    float total;         /* beats in current step */
    float left;          /* beats remaining */
    float gate;          /* note-off point (beats elapsed) for articulation */
    int   held;
    int   done;
} SongTrack;

#ifndef SONG_BLOCK
#define SONG_BLOCK 128
#endif

static void song_play(synth_t *s, song_sink sink, void *ctx) {
    /* Six real parts from the score. Strings use a saw wave + ensemble detune
     * + vibrato to sound bowed; the clarinet doubling uses a square for reedy
     * contrast. A softer attack (~12-18 ms) gives the bowed swell. Octaves are
     * as written - no transpose. */
    SongTrack tr[6] = {
        /* steps     len          v  oct  wave         A      D     S     R      gain  duty  detune vibD vibR */
        { kMelody,   kMelodyLen,  0,  0, SYNTH_SAW,    {0.012f,0.06f,0.65f,0.10f}, 0.20f,0.5f,  0.0f, 11.f,5.6f, 0,0,0,0,0,0 }, /* Violins 1 */
        { kHarmony,  kHarmonyLen, 1,  0, SYNTH_SAW,    {0.014f,0.06f,0.65f,0.10f}, 0.13f,0.5f, +7.0f, 11.f,5.2f, 0,0,0,0,0,0 }, /* Violins 2 */
        { kViola,    kViolaLen,   2,  0, SYNTH_SAW,    {0.016f,0.06f,0.65f,0.12f}, 0.13f,0.5f, +4.0f, 10.f,5.4f, 0,0,0,0,0,0 }, /* Violas    */
        { kCello,    kCelloLen,   3,  0, SYNTH_SAW,    {0.016f,0.06f,0.65f,0.12f}, 0.14f,0.5f, -5.0f, 10.f,5.0f, 0,0,0,0,0,0 }, /* Cellos    */
        { kBass,     kBassLen,    4,  0, SYNTH_SAW,    {0.014f,0.06f,0.70f,0.14f}, 0.20f,0.5f,  0.0f,  5.f,5.0f, 0,0,0,0,0,0 }, /* Basses    */
        { kWind,     kWindLen,    5,  0, SYNTH_SQUARE, {0.010f,0.05f,0.60f,0.10f}, 0.12f,0.5f, -7.0f,  8.f,5.5f, 0,0,0,0,0,0 }, /* Clarinets */
    };
    const int NT = 6;

    /* Apply the per-voice timbre (detune/vibrato) once; stagger LFO phase so
     * the sections don't all wobble in lockstep (more ensemble). */
    for (int i = 0; i < NT; ++i) {
        synth_voice_t *v = &s->voice[tr[i].voice];
        v->detune_cents    = tr[i].detune;
        v->vib_depth_cents = tr[i].vib_depth;
        v->vib_rate        = tr[i].vib_rate;
        v->vib_phase       = (uint32_t)i << 28;   /* stagger LFO phase */
    }

    int16_t block[SONG_BLOCK * 2];
    const float beats_per_block =
        (float)SONG_BLOCK / (float)SYNTH_SAMPLE_RATE * (kSongBPM / 60.0f);

    int tail = 0;  /* extra blocks after all tracks finish, for release tails */
    for (;;) {
        int all_done = 1;
        for (int i = 0; i < NT; ++i) {
            SongTrack *t = &tr[i];
            if (t->done) continue;
            all_done = 0;

            if (t->left <= 1e-6f) {
                t->idx++;
                if (t->idx >= t->len) {
                    synth_note_off(&s->voice[t->voice]);
                    t->held = 0;
                    t->done = 1;
                    continue;
                }
                SongNote n = t->steps[t->idx];
                t->total = t->left = n.beats;
                if (n.midi < 0) {
                    synth_note_off(&s->voice[t->voice]);
                    t->held = 0;
                } else {
                    synth_voice_t *v = &s->voice[t->voice];
                    v->env  = t->env;
                    v->gain = t->gain;
                    v->duty = t->duty;
                    synth_note_on(v, synth_note_freq(n.midi + t->octave), t->wave);
                    t->held = 1;
                    t->gate = n.beats * 0.85f;   /* clip note short = articulation */
                }
            } else if (t->held && (t->total - t->left) >= t->gate) {
                synth_note_off(&s->voice[t->voice]);
                t->held = 0;
            }
        }

        if (all_done) {
            if (++tail > 64) break;   /* ~0.37s of release tail then stop */
        }

        synth_render(s, block, SONG_BLOCK);
        sink(block, SONG_BLOCK, ctx);

        for (int i = 0; i < NT; ++i)
            if (!tr[i].done) tr[i].left -= beats_per_block;
    }
}

#endif /* SONG_PLAYER_H */
