/*
 * 02_sfx - game sound effects: "tones shaped over time".
 *
 * A handful of classic retro SFX built from one synth voice by sweeping its
 * pitch and shaping the envelope: coin pickup, laser zap, power-up arpeggio,
 * and a noise explosion. The chiptune music demo is separate (03_chiptune).
 *
 * Uses the fixed-point synth engine (the MAX98357A_Audio library) - integer per-sample
 * loop, no FPU needed. Builds unchanged on Pico and ESP32.
 *
 * Requires the MAX98357A_Audio library (provides <synth.h>, <audio_out.h>).
 */
#define SYNTH_SAMPLE_RATE 44100
#define SYNTH_VOICES 6
#include <synth.h>
#include <audio_out.h>

AudioOut audio;
synth_t synth;
static int16_t block[128 * 2];

/* render `ms` of audio, sweeping voice 0 from f0..f1 Hz (f0==f1 = steady) */
static void play_ms(uint32_t ms, float f0, float f1) {
    const size_t frames = sizeof(block) / sizeof(block[0]) / 2;
    uint32_t total = (uint32_t)((uint64_t)ms * SYNTH_SAMPLE_RATE / 1000), done = 0;
    while (done < total) {
        float t = (float)done / (float)total;
        synth.voice[0].freq = f0 + (f1 - f0) * t;
        size_t n = frames;
        if (total - done < n) n = total - done;
        synth_render(&synth, block, n);
        for (size_t i = 0; i < n; ++i) audio.writeStereo(block[2*i], block[2*i+1]);
        done += n;
    }
}

static void coin() {
    synth_init(&synth);
    synth.voice[0].wave = SYNTH_SQUARE;
    synth.voice[0].env  = (synth_env_t){0.001f, 0.05f, 0.0f, 0.08f};
    synth_note_on(&synth.voice[0], synth_note_freq(83), SYNTH_SQUARE);  /* B5 */
    play_ms(60, synth_note_freq(83), synth_note_freq(83));
    synth_note_on(&synth.voice[0], synth_note_freq(88), SYNTH_SQUARE);  /* E6 */
    play_ms(180, synth_note_freq(88), synth_note_freq(88));
    synth_note_off(&synth.voice[0]);
    play_ms(200, synth_note_freq(88), synth_note_freq(88));
}

static void laser() {
    synth_init(&synth);
    synth.voice[0].wave = SYNTH_SAW;
    synth.voice[0].env  = (synth_env_t){0.001f, 0.2f, 0.2f, 0.1f};
    synth_note_on(&synth.voice[0], 1200.0f, SYNTH_SAW);
    play_ms(300, 1200.0f, 200.0f);          /* descending zap */
    synth_note_off(&synth.voice[0]);
    play_ms(200, 200.0f, 200.0f);
}

static void powerup() {
    synth_init(&synth);
    synth.voice[0].wave = SYNTH_SQUARE;
    synth.voice[0].env  = (synth_env_t){0.001f, 0.03f, 0.4f, 0.05f};
    static const int arp[] = {60, 64, 67, 72, 76};   /* C E G C E */
    for (int i = 0; i < 5; ++i) {
        float f = synth_note_freq(arp[i]);
        synth_note_on(&synth.voice[0], f, SYNTH_SQUARE);
        play_ms(70, f, f);
    }
    synth_note_off(&synth.voice[0]);
    play_ms(150, synth_note_freq(76), synth_note_freq(76));
}

static void explosion() {
    synth_init(&synth);
    synth.voice[0].wave = SYNTH_NOISE;
    synth.voice[0].env  = (synth_env_t){0.001f, 0.6f, 0.0f, 0.4f};
    synth_note_on(&synth.voice[0], 800.0f, SYNTH_NOISE);
    play_ms(600, 800.0f, 60.0f);            /* noise, pitch falling away */
    synth_note_off(&synth.voice[0]);
    play_ms(200, 60.0f, 60.0f);
}

/* feed `ms` of silence so the amp stays quiet between effects (no underrun) */
static void gap(uint32_t ms) {
    const size_t frames = sizeof(block) / sizeof(block[0]) / 2;
    uint32_t total = (uint32_t)((uint64_t)ms * SYNTH_SAMPLE_RATE / 1000), done = 0;
    while (done < total) {
        size_t n = frames;
        if (total - done < n) n = total - done;
        for (size_t i = 0; i < n; ++i) audio.writeStereo(0, 0);
        done += n;
    }
}

void setup() {
    Serial.begin(115200);
    synth_init(&synth);
    if (!audio.begin(SYNTH_SAMPLE_RATE)) {
        Serial.println("I2S init failed");
        while (true) { delay(1000); }
    }
    /* play the set once, then go quiet (reset to replay) */
    coin();      gap(400);
    laser();     gap(400);
    powerup();   gap(400);
    explosion();
    Serial.println("done");
}

void loop() {
    audio.writeStereo(0, 0);   /* silence */
}
