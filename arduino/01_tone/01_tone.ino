/*
 * 01_tone - the "440 Hz, A!" demo.
 *
 * Streams a continuous concert-A tone to the MAX98357A over I2S. Flip
 * USE_SQUARE to 1 to send a square wave instead - that's the one that shows
 * up cleanly as PCM steps on the scope in the video.
 *
 * Builds unchanged on Raspberry Pi Pico (arduino-pico) and ESP32
 * (arduino-esp32 v3.x). Pins live in audio_out.h.
 *
 * Requires the MAX98357A_Audio library, which provides <tone.h> and
 * <audio_out.h> (install it, or build with --library ../../MAX98357A_Audio).
 */
#define TONE_SAMPLE_RATE 44100
#include <tone.h>
#include <audio_out.h>

#define USE_SQUARE 0     /* 0 = sine, 1 = square (scope-friendly) */

static const float kFreq = 10000.0f;       /* concert A */
static const float kAmplitude = 0.6f;    /* leave headroom */

AudioOut audio;
static uint32_t phase = 0;

/* one block of stereo frames rendered at a time */
static int16_t block[256 * 2];

void setup() {
    Serial.begin(115200);
    if (!audio.begin(TONE_SAMPLE_RATE)) {
        Serial.println("I2S init failed");
        while (true) { delay(1000); }
    }
    Serial.println("playing 440 Hz - A! (continuous, for scoping)");
}

void loop() {
    /* continuous tone */
    const size_t frames = sizeof(block) / sizeof(block[0]) / 2;
    tone_render(block, frames, kFreq, kAmplitude, &phase, USE_SQUARE);
    for (size_t i = 0; i < frames; ++i) {
        audio.writeStereo(block[2 * i], block[2 * i + 1]);
    }
}
