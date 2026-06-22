/*
 * 03_chiptune - a 6-voice chiptune of Beethoven's 5th (1st movement).
 *
 * Four string parts (Violins 1 / Violins 2 / Violas / Basses) plus Cellos and
 * a Clarinet doubling, transcribed from the score - see song.h. The strings
 * use a saw wave + ensemble detune + vibrato to sound bowed.
 *
 * The synth engine (the MAX98357A_Audio library) and sequencer (song_player.h) are portable
 * fixed-point C - integer per-sample loop, no FPU needed - so this builds
 * unchanged on Pico and ESP32. Game SFX are a separate demo (02_sfx).
 *
 * Requires the MAX98357A_Audio library (<synth.h>, <audio_out.h>); song.h and
 * song_player.h are local to this sketch.
 */
#define SYNTH_SAMPLE_RATE 44100
#define SYNTH_VOICES 6
#include <synth.h>
#include "song.h"
#include "song_player.h"
#include <audio_out.h>

AudioOut audio;
synth_t synth;

/* push each rendered block to the MAX98357A */
static void i2s_sink(const int16_t *stereo, size_t frames, void *ctx) {
    (void)ctx;
    for (size_t i = 0; i < frames; ++i)
        audio.writeStereo(stereo[2 * i], stereo[2 * i + 1]);
}

void setup() {
    Serial.begin(115200);
    synth_init(&synth);
    if (!audio.begin(SYNTH_SAMPLE_RATE)) {
        Serial.println("I2S init failed");
        while (true) { delay(1000); }
    }
    song_play(&synth, i2s_sink, NULL);   /* play once (reset to replay) */
    Serial.println("done");
}

void loop() {
    audio.writeStereo(0, 0);   /* silence */
}
