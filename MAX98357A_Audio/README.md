# MAX98357A_Audio

A tiny, **fixed-point** (FPU-free) audio engine + I2S output for the
[MAX98357A](https://www.analog.com/en/products/max98357a.html) class-D
amplifier. One codebase builds on both the **Raspberry Pi Pico / RP2040**
(arduino-pico core) and the **ESP32** (arduino-esp32 v3.x).

The per-sample DSP is integer-only (uint32 phase accumulators, int16 output),
modelled on the pico-gamer engine, so it runs comfortably on the Cortex-M0+,
which has no hardware floating point. Floating point is used only at note-setup
and once per audio block (to turn Hz + cents into a phase increment) — never per
sample.

Companion library for the *Signal Drift* MAX98357A video.

---

## Contents

- [Install](#install)
- [Quick start](#quick-start)
- [Wiring](#wiring)
- [How playback works](#how-playback-works)
- [`audio_out.h` — the I2S sink](#audio_outh--the-i2s-sink)
- [`tone.h` — tone generator](#toneh--tone-generator)
- [`synth.h` — chiptune synth](#synthh--chiptune-synth)
- [Recipes](#recipes)
- [Performance & limits](#performance--limits)
- [Gotchas](#gotchas)

---

## Install

This library is **not** in the Arduino Library Manager — install it locally by
any one of:

- **Arduino IDE:** zip the `MAX98357A_Audio/` folder →
  *Sketch → Include Library → Add .ZIP Library…*
- **Manual:** copy the `MAX98357A_Audio/` folder into your sketchbook
  `libraries/` directory (`~/Documents/Arduino/libraries/` on macOS,
  `Documents\Arduino\libraries\` on Windows).
- **arduino-cli, no install:** point `--library` at this folder and give your
  sketch's path (e.g. one of the parent repo's `arduino/` examples):
  ```
  arduino-cli compile -b rp2040:rp2040:rpipico --library /path/to/MAX98357A_Audio /path/to/your_sketch
  arduino-cli compile -b esp32:esp32:esp32     --library /path/to/MAX98357A_Audio /path/to/your_sketch
  ```

Requires the **arduino-pico** core (Earle Philhower) for RP2040, or
**arduino-esp32 v3.x** for ESP32.

## Quick start

```cpp
#define TONE_SAMPLE_RATE 44100      // must come BEFORE the include
#include <tone.h>
#include <audio_out.h>

AudioOut  audio;
uint32_t  phase = 0;                // tone.h carries phase across calls
int16_t   block[256 * 2];           // 256 stereo frames = 512 int16

void setup() {
  audio.begin(44100);               // same rate you compiled the tone for
}

void loop() {
  // render a block of 440 Hz sine at 0.6 amplitude, then push it out
  tone_render(block, 256, 440.0f, 0.6f, &phase, /*square=*/0);
  for (int i = 0; i < 256; i++)
    audio.writeStereo(block[2*i], block[2*i + 1]);
}
```

## Wiring

| MAX98357A | Pico (arduino-pico) | ESP32 | notes |
|-----------|---------------------|-------|-------|
| `BCLK`  | GP3 | GP26 | bit clock |
| `LRCLK` | GP4 (**= BCLK+1, forced**) | GP25 | word / left-right clock |
| `DIN`   | GP2 | GP22 | I2S data in |
| `GAIN`  | GND  | GND  | sets 12 dB; see below |
| `SD`    | high / floating | high / floating | enable + channel select |
| `VIN`   | 2.5–5.5 V | 2.5–5.5 V | logic-level safe for 3.3 V parts |
| `GND`   | GND  | GND  | |

- **`SD` (shutdown / channel select):** pulled low = shutdown. Left floating (it
  has an internal divider) or high = play **(Left + Right) / 2**. The exact
  voltage selects Left-only / Right-only / average — see the datasheet. For
  these mono demos, leave it floating or tie high.
- **`GAIN` (datasheet Table 8 — note GND gives *more* gain than VDD):**
  GND via 100 kΩ = **15 dB**, GND = **12 dB**, floating = **9 dB**, VDD = **6 dB**,
  VDD via 100 kΩ = **3 dB**. Tying `GAIN` to GND (12 dB) is the usual choice.
  The amp is **mono** (one speaker on `+`/`-`), so the library sends the same
  signal to both I2S slots.
- **Pico `LRCLK` is hard-wired to `BCLK + 1`** by the arduino-pico I2S driver —
  you can't put it on an arbitrary pin. On ESP32 it's free (`AUDIO_LRCLK_PIN`).

Override pins with build flags or `#define`s **before** including `audio_out.h`:
```cpp
#define AUDIO_BCLK_PIN 10
#define AUDIO_DOUT_PIN 12
#include <audio_out.h>
// or: arduino-cli ... --build-property compiler.cpp.extra_flags=-DAUDIO_DOUT_PIN=12
```

## How playback works

The whole library follows one pattern: **render a block of PCM, then push it to
the amp.**

1. A generator (`tone_render` or `synth_render`) fills a buffer with
   **interleaved stereo `int16`** — `out[0]=L0, out[1]=R0, out[2]=L1, …`. A
   block of *N* frames needs an `int16[N*2]` buffer.
2. You hand those samples to `AudioOut::writeStereo(l, r)`, which queues them to
   the I2S DMA. When the DMA queue is full, `writeStereo` **blocks** until space
   frees up — that's what paces your loop to the sample rate. You don't need a
   timer.

Block size is up to you (64–512 frames is typical). Smaller = lower latency and
RAM; larger = fewer function calls. 128–256 is a good default.

The **sample rate must match** everywhere: the `*_SAMPLE_RATE` you define before
including, and the value you pass to `audio.begin()`. The library can't infer
one from the other.

## `audio_out.h` — the I2S sink

One class, `AudioOut`, hides the per-core I2S API difference (Pico's `<I2S.h>`
vs ESP32's `<ESP_I2S.h>`).

```cpp
AudioOut audio;

bool ok = audio.begin(uint32_t sample_rate);   // configure + start I2S; false on failure
void     audio.writeStereo(int16_t l, int16_t r);  // queue one frame; blocks when full
```

- `begin()` sets up 16-bit stereo I2S on the wiring pins above. Call once in
  `setup()`. Returns `false` if the peripheral won't initialize.
- `writeStereo()` is the only output call — even for mono sources, pass the same
  value to both channels. It is **blocking/back-pressured** by the DMA queue, so
  a tight `while` loop calling it runs in real time without any extra timing
  code.

## `tone.h` — tone generator

```cpp
void tone_render(int16_t *out, size_t frames,
                 float freq, float amplitude,
                 uint32_t *phase, int square);
```

| param | meaning |
|-------|---------|
| `out` | buffer of at least `frames*2` int16 (interleaved stereo) |
| `frames` | number of stereo frames to generate |
| `freq` | frequency in Hz (`440.0f` = concert A) |
| `amplitude` | `0.0`–`1.0`; keep ≤ ~0.8 for headroom |
| `phase` | uint32 accumulator carried **between calls** — init to `0`, pass the same pointer each time so the waveform stays continuous (no clicks) |
| `square` | `0` = sine (256-entry table), non-zero = square (the clean steps you see on a scope) |

```cpp
#define TONE_SAMPLE_RATE 44100   // before include; match audio.begin()
#include <tone.h>
```

The sine table is built **once** on first use; after that the inner loop is pure
integer. Square needs no table.

## `synth.h` — chiptune synth

A small polyphonic synth: several **voices**, each an oscillator shaped by an
ADSR envelope, with optional detune + vibrato. It mixes all voices to
interleaved stereo `int16`.

```cpp
#define SYNTH_SAMPLE_RATE 44100   // before include; match audio.begin()
#define SYNTH_VOICES 6            // optional, default 6
#include <synth.h>
```

### Types

```cpp
typedef enum { SYNTH_SQUARE, SYNTH_SAW, SYNTH_TRIANGLE, SYNTH_SINE, SYNTH_NOISE } synth_wave_t;
typedef struct { float attack, decay, sustain, release; } synth_env_t;  // sec, sec, 0..1, sec
typedef struct { synth_voice_t voice[SYNTH_VOICES]; } synth_t;
```
(`SYNTH_SINE` uses a 256-entry table built once at startup, so the per-sample
cost is just an integer lookup — like `tone.h`.)

### Voice configuration

Set these fields on `synth.voice[i]` **before** calling `synth_note_on` (they're
converted to fixed-point there). `detune`/`vibrato` are read per-block in
`synth_render`, so they can be changed any time.

| field | type | meaning |
|-------|------|---------|
| `wave` | `synth_wave_t` | oscillator (also passed to `synth_note_on`) |
| `env` | `synth_env_t` | attack/decay/release in **seconds**, sustain `0..1` |
| `gain` | `float` | per-voice level `0..1` (see clipping note below) |
| `duty` | `float` | square-wave duty `0..1` (`0.5` = square) |
| `freq` | `float` | base frequency in Hz (set via `synth_note_on`) |
| `detune_cents` | `float` | constant pitch offset — detune voices a few cents for an ensemble/"stringy" shimmer |
| `vib_depth_cents` | `float` | vibrato depth (e.g. `10`) |
| `vib_rate` | `float` | vibrato LFO rate in Hz (e.g. `5.5`) |

### Functions

```cpp
void  synth_init(synth_t *s);                 // reset all voices to idle defaults
float synth_note_freq(int midi);              // MIDI note -> Hz (69 = A4 = 440)
void  synth_note_on (synth_voice_t *v, float freq, synth_wave_t wave); // start a note
void  synth_note_off(synth_voice_t *v);       // enter the release stage
void  synth_render  (synth_t *s, int16_t *out, size_t frames);         // mix one block
```

Typical pattern:

```cpp
synth_t s;
synth_init(&s);

s.voice[0].gain = 0.5f;
s.voice[0].env  = (synth_env_t){0.005f, 0.08f, 0.6f, 0.15f};   // A D S R
synth_note_on(&s.voice[0], synth_note_freq(69), SYNTH_SAW);    // play A4

int16_t block[128 * 2];
// ...each audio block:
synth_render(&s, block, 128);
for (int i = 0; i < 128; i++) audio.writeStereo(block[2*i], block[2*i+1]);

// later, to stop the note ringing:
synth_note_off(&s.voice[0]);   // it fades over env.release, then goes idle
```

A note keeps sounding (attack → decay → sustain) until you call
`synth_note_off`, which starts the release; the voice goes idle once release
finishes. Re-calling `synth_note_on` retriggers from the attack.

## Recipes

**A short beep (envelope, no manual timing):**
```cpp
s.voice[0].env = (synth_env_t){0.001f, 0.05f, 0.0f, 0.08f};  // pluck: no sustain
synth_note_on(&s.voice[0], 880.0f, SYNTH_SQUARE);            // decays to silence on its own
```

**A pitch-swept SFX (laser/coin):** change `freq` between blocks; `synth_render`
picks up the new value each block.
```cpp
for (float f = 1200; f > 200; f -= 20) {
  s.voice[0].freq = f;
  synth_render(&s, block, 128);
  for (int i = 0; i < 128; i++) audio.writeStereo(block[2*i], block[2*i+1]);
}
```

**A chord (polyphony):** trigger several voices, then render once — all active
voices are summed.
```cpp
synth_note_on(&s.voice[0], synth_note_freq(60), SYNTH_SAW);  // C
synth_note_on(&s.voice[1], synth_note_freq(64), SYNTH_SAW);  // E
synth_note_on(&s.voice[2], synth_note_freq(67), SYNTH_SAW);  // G
// synth_render mixes voices 0..2
```

**"Stringy" ensemble:** use `SYNTH_SAW`, give doubled voices a few cents of
detune, and add light vibrato.
```cpp
s.voice[1].detune_cents    = +7.0f;   // vs voice[0] at 0
s.voice[1].vib_depth_cents = 11.0f;
s.voice[1].vib_rate        = 5.5f;
```

A worked multi-voice sequencer (Beethoven's 5th) lives in the parent repo at
`arduino/03_chiptune/song_player.h` + `song.h`.

## Performance & limits

- **Per-sample work is integer only** (oscillator, envelope, mix). The only
  floats are at `synth_note_on` (env/gain/freq → fixed-point) and once per block
  in `synth_render` (an `exp2f` per active voice for detune/vibrato). On a
  125 MHz M0+ this comfortably runs 6 voices at 44.1 kHz.
- **Mixing & clipping:** each voice is scaled by its `gain` and the sum is
  clamped to int16. Keep the **sum of active `gain`s ≲ 1.0** to avoid clipping
  (the default `1/SYNTH_VOICES` per voice is safe for all voices at once).
- **Mono amplifier:** the MAX98357A drives one speaker, so left == right here.
- **Sample rates** 8–96 kHz work; 22.05 or 44.1 kHz are typical. Higher rates =
  more CPU per second of audio.

## Gotchas

- **`#define …_SAMPLE_RATE` and `SYNTH_VOICES` *before* the `#include`** — they
  configure the header at compile time.
- The rate you compile for **must equal** the rate passed to `audio.begin()`.
- Generators output **interleaved stereo**: a block of *N* frames needs
  `int16[N*2]`.
- On Pico, `LRCLK` is forced to `BCLK + 1`; don't try to remap it.
- Set a voice's `gain`/`duty`/`env` **before** `synth_note_on` (converted then);
  `detune`/`vibrato` may be changed any time.

---

See the parent repo's `arduino/` example sketches for full working demos:
`01_tone`, `02_sfx`, `03_chiptune`, `04_wav`, `05_mp3`.
