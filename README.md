# MAX98357A audio demos

Companion code for the *Signal Drift* MAX98357A video — five Arduino demos for
the MAX98357A I2S class-D amp, building on both the **Raspberry Pi Pico
(RP2040)** and the **ESP32**.

| # | Demo | Plays |
|---|------|-------|
| 01 | `tone` | a continuous test tone (for scoping) |
| 02 | `sfx` | game SFX: coin, laser, power-up, explosion |
| 03 | `chiptune` | a 6-voice chiptune of Beethoven's 5th |
| 04 | `wav` | a raw-PCM clip baked into flash |
| 05 | `mp3` | a software-decoded MP3 |

The shared audio code is the local `MAX98357A_Audio` library; the sketches are
in `arduino/`.

## Dependencies

```bash
# arduino-cli (macOS; see arduino.cc for other platforms)
brew install arduino-cli

# board cores: arduino-pico (RP2040) + arduino-esp32 (ESP32)
arduino-cli core update-index \
  --additional-urls https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json \
  --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install rp2040:rp2040 \
  --additional-urls https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json
arduino-cli core install esp32:esp32 \
  --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json

# library for the MP3 demo only
arduino-cli lib install ESP8266Audio
```

The `MAX98357A_Audio` library is **local** — no install; the build commands pass
it with `--library ./MAX98357A_Audio`. (Tested with `rp2040:rp2040` 5.5.0,
`esp32:esp32` 3.3.8, `ESP8266Audio` 2.4.1.)

## Wiring

| MAX98357A | Pico (default) | ESP32 (default) | Notes |
|-----------|----------------|-----------------|-------|
| `BCLK`  | GP3 | GP26 | bit clock |
| `LRCLK` | GP4 | GP25 | on Pico, **must be BCLK+1** |
| `DIN`   | GP2 | GP22 | I2S data |
| `SD`    | 3V3 | 3V3 | tie high → enable + select **left** channel |
| `GAIN`  | GND | GND | 12 dB |
| `VIN`   | 3V3 or 5V | 3V3 or 5V | 2.5–5.5 V (5 V = louder) |
| `GND`   | GND | GND | |
| speaker | `OUT+` / `OUT-` | `OUT+` / `OUT-` | |

Change pins with build flags: `-DAUDIO_BCLK_PIN=`, `-DAUDIO_DOUT_PIN=`, and on
ESP32 `-DAUDIO_LRCLK_PIN=` (on Pico LRCLK is always BCLK+1, so it's not settable).
On a **classic ESP32**, avoid GPIO 6–11 (wired to the flash).

## Running a demo

Find the port: `arduino-cli board list`.

**Pico (RP2040)** — uses the default pins, no flags:
```
arduino-cli compile --upload -p /dev/cu.usbmodemXXXX -b rp2040:rp2040:rpipico \
  --library ./MAX98357A_Audio arduino/01_tone
```
First flash: hold **BOOTSEL** while plugging in the Pico.

**ESP32-S3** — example wired to GP5/6/7:
```
arduino-cli compile --upload -p /dev/cu.usbmodemXXXX -b esp32:esp32:esp32s3:CDCOnBoot=cdc \
  --library ./MAX98357A_Audio \
  --build-property "compiler.cpp.extra_flags=-DAUDIO_BCLK_PIN=5 -DAUDIO_LRCLK_PIN=6 -DAUDIO_DOUT_PIN=7" \
  arduino/01_tone
```

Swap `arduino/01_tone` for any demo. The `wav` and `mp3` clips are ~1.5 MB, so on
ESP32 add `PartitionScheme=huge_app`:
```
... -b esp32:esp32:esp32s3:PartitionScheme=huge_app,CDCOnBoot=cdc ... arduino/05_mp3
```

`05_mp3` plays a 1:38 clip by default; add `-DMP3_VARIANT=MP3_FULL` for the whole
8:39 movement (lo-fi). Replace the baked-in audio by regenerating the headers:
```
python3 tools/wav_to_header.py clip.wav -o arduino/04_wav/pcm_cd.h -n pcm_cd        # WAV
xxd -i -n music_good clip.mp3 | sed '1s/^/const /' > arduino/05_mp3/music_good.h    # MP3 (note the const)
```

## Pico vs ESP32

| | Pico (RP2040) | ESP32 / ESP32-S3 |
|---|---|---|
| board (`-b`) | `rp2040:rp2040:rpipico` | `esp32:esp32:esp32s3` |
| LRCLK pin | forced to **BCLK+1** | any (`-DAUDIO_LRCLK_PIN=`) |
| `wav`/`mp3` (~1.5 MB) | fits the flat 2 MB flash | needs `PartitionScheme=huge_app` |
| upload | hold **BOOTSEL** for the first flash | add **`CDCOnBoot=cdc`** so the serial port survives reboots |
| float | no FPU (the audio engine is fixed-point) | has an FPU |
