/*
 * audio_out.h - one I2S sink, two cores.
 *
 * This is the shim that lets a single Arduino sketch drive the MAX98357A on
 * BOTH the Raspberry Pi Pico (arduino-pico / earlephilhower core) and the
 * ESP32 (arduino-esp32 v3.x). The audio *generation* code (shared/tone.h,
 * shared/synth.h) is already portable; only the I2S transport differs, and
 * it's hidden here behind AudioOut.
 *
 *   AudioOut audio;
 *   audio.begin(44100);
 *   audio.writeStereo(left, right);   // blocks until the sample is queued
 *
 * Pin defaults can be overridden with -D flags or #defines before include.
 *
 * Note: for WAV/MP3 file playback, prefer the ESP8266Audio library (see
 * 03_wav / 04_mp3) - it already abstracts both cores and adds the decoders.
 * This shim is for feeding raw generated samples (tones, the synth).
 */
#ifndef AUDIO_OUT_H
#define AUDIO_OUT_H

#include <Arduino.h>
#include <stdint.h>

#if defined(ARDUINO_ARCH_RP2040)
/* ---------------- Raspberry Pi Pico (earlephilhower core) ------------- */
#include <I2S.h>

#ifndef AUDIO_BCLK_PIN
#define AUDIO_BCLK_PIN 3           /* LRCLK is forced to BCLK+1 (=GP4) */
#endif
#ifndef AUDIO_DOUT_PIN
#define AUDIO_DOUT_PIN 2
#endif

class AudioOut {
public:
    AudioOut() : i2s_(OUTPUT) {}

    bool begin(uint32_t sample_rate) {
        i2s_.setBCLK(AUDIO_BCLK_PIN);      /* DATA/LRCLK derive from this */
        i2s_.setDATA(AUDIO_DOUT_PIN);
        i2s_.setBitsPerSample(16);
        i2s_.setBuffers(8, 256);           /* DMA buffers: count, words each */
        return i2s_.begin(sample_rate);
    }

    inline void writeStereo(int16_t l, int16_t r) {
        i2s_.write16(l, r);                /* blocks if the queue is full */
    }

private:
    I2S i2s_;
};

#elif defined(ARDUINO_ARCH_ESP32)
/* ---------------- ESP32 (arduino-esp32 v3.x, ESP_I2S) ----------------- */
#include <ESP_I2S.h>

#ifndef AUDIO_BCLK_PIN
#define AUDIO_BCLK_PIN 26
#endif
#ifndef AUDIO_LRCLK_PIN
#define AUDIO_LRCLK_PIN 25
#endif
#ifndef AUDIO_DOUT_PIN
#define AUDIO_DOUT_PIN 22
#endif

class AudioOut {
public:
    bool begin(uint32_t sample_rate) {
        /* setPins(bclk, ws/lrclk, dout, din=-1, mclk=-1) */
        i2s_.setPins(AUDIO_BCLK_PIN, AUDIO_LRCLK_PIN, AUDIO_DOUT_PIN, -1, -1);
        return i2s_.begin(I2S_MODE_STD, sample_rate,
                          I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    }

    inline void writeStereo(int16_t l, int16_t r) {
        int16_t frame[2] = { l, r };
        i2s_.write((uint8_t *)frame, sizeof(frame));  /* blocks via DMA */
    }

private:
    I2SClass i2s_;
};

#else
#error "audio_out.h supports ARDUINO_ARCH_RP2040 and ARDUINO_ARCH_ESP32 only"
#endif

#endif /* AUDIO_OUT_H */
