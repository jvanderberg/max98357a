/*
 * 05_mp3 - decode an MP3 from flash and play it.
 *
 * The video's punchline: the same ~1.5 MB of flash that held only ~9 s of raw
 * CD PCM (04_wav) holds a LOT more as MP3, because a modern MCU can decode it
 * in software. Two variants make the bitrate tradeoff:
 *
 *   GOOD : 128 kbps (= the source) -> 1:38 of music, sounds like the CD clip
 *   FULL : 24 kbps mono            -> the WHOLE 8:39 movement, but lo-fi
 *
 * Same 1.5 MB either way. Pick one with MP3_VARIANT below.
 *
 * Uses Earle Philhower's ESP8266Audio library - ONE library that targets
 * ESP8266, ESP32 AND RP2040/arduino-pico, so this sketch has no #ifdefs.
 *   Library Manager -> "ESP8266Audio" (by Earle F. Philhower, III)
 *
 * Bake your own - note the `const`, or the array lands in RAM and the link
 * fails (1.5 MB won't fit a Pico's 264 KB of RAM):
 *   xxd -i -n music_good clip.mp3 | sed '1s/^/const /' > music_good.h
 */
#include "AudioGeneratorMP3.h"
#include "AudioFileSourcePROGMEM.h"
#include "AudioOutputI2S.h"

#define MP3_GOOD 1
#define MP3_FULL 2
#ifndef MP3_VARIANT
#define MP3_VARIANT MP3_GOOD
#endif

#if MP3_VARIANT == MP3_GOOD
  #include "music_good.h"
  #define MP3_DATA music_good
  #define MP3_LEN  music_good_len
#else
  #include "music_full.h"
  #define MP3_DATA music_full
  #define MP3_LEN  music_full_len
#endif

/* pins overridable with -DAUDIO_BCLK_PIN=.. etc; per-arch defaults otherwise */
#if defined(ARDUINO_ARCH_RP2040)
  #ifndef AUDIO_BCLK_PIN
  #define AUDIO_BCLK_PIN 3
  #endif
  #ifndef AUDIO_LRCLK_PIN
  #define AUDIO_LRCLK_PIN 4      /* earlephilhower I2S: LRCLK = BCLK + 1 */
  #endif
  #ifndef AUDIO_DOUT_PIN
  #define AUDIO_DOUT_PIN 2
  #endif
#else /* ESP32 */
  #ifndef AUDIO_BCLK_PIN
  #define AUDIO_BCLK_PIN 26
  #endif
  #ifndef AUDIO_LRCLK_PIN
  #define AUDIO_LRCLK_PIN 25
  #endif
  #ifndef AUDIO_DOUT_PIN
  #define AUDIO_DOUT_PIN 22
  #endif
#endif

AudioGeneratorMP3       *mp3;
AudioFileSourcePROGMEM  *file;
AudioOutputI2S          *out;

void setup() {
    Serial.begin(115200);

    file = new AudioFileSourcePROGMEM(MP3_DATA, MP3_LEN);
    out  = new AudioOutputI2S();
    out->SetPinout(AUDIO_BCLK_PIN, AUDIO_LRCLK_PIN, AUDIO_DOUT_PIN);   /* BCLK, LRCLK, DOUT */
    out->SetGain(0.8f);

    mp3 = new AudioGeneratorMP3();
    mp3->begin(file, out);
    Serial.printf("decoding MP3 (%u bytes)...\n", MP3_LEN);
}

void loop() {
    if (mp3->isRunning()) {
        if (!mp3->loop()) {      /* pump the decoder; false == finished */
            mp3->stop();
            Serial.println("done");
        }
    } else {
        delay(1000);
    }
}
