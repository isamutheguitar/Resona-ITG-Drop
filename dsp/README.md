# ITG DROP DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**Sound Module ID:** `org.itg.drop-dsp`  
**Version:** `0.8.0` (Resona Platform ABI 2, 48 kHz Native, C++17 Hybrid Guitar MR-STFT + Bass WSOLA)  
**License:** GNU General Public License v3.0 (GPL-3.0, per Resona SDK 1.0.0)

![ITG DROP DSP screen](images/screen.png)

A high-headroom 48 kHz native drop-tuning DSP engine for the LIVTRA Resona Box, engineered to down-tune guitar chords and bass grooves cleanly from `-1` to `-7` semitones, `-1 OCT` (`-12 st`), or `O+D` (Octave + Dry).  

**What's new in `v0.8.0`**: Replaced Bass mode with a full-band 48 kHz pitch-synchronized WSOLA engine with integer/fractional lag separation and flat low-end response, eliminating upper dissonant ghost tones and extended-runtime high-frequency crackle while cutting Bass CPU load to ~4.8%.

## Dual-Engine Instrument Profiles (`GUITAR` / `BASS`)

- **`GUITAR` Mode (Hybrid Dual-Band MR-STFT, `597`-sample / `12.44 ms` latency)**:
  - **LF Band (`< 375 Hz`, `24 kHz` via 23-tap Halfband FIR, `N = 2048, H = 64, M = 256`, `11.72 Hz/bin`, `Tukey r = 1536`, `45 Hz` HPF)** — Preserves polyphonic low-end chord clarity (`Epow`, `Em`, `Amaj`).
  - **HF Band (`>= 375 Hz`, `48 kHz` native, `N = 2048, H = 128, M = 512`, `Hann r = 1792`, `23.44 Hz/bin`, `<= 12.00 kHz`)** — Eliminates transient double-attack smear (`dip_bloom: 0.05`) with `-59.4 to -65.4 dB` hardware ASR.
- **`BASS` Mode (Full-Band `48 kHz` Pitch-Synchronized WSOLA)**:
  - **Pure Full-Band Time-Domain Shifting (`15 Hz` HPF, `4096`-sample ring, `16 ms` Hann crossfade)** — Delivers tight, natural `E1` / `B0` sub-bass fundamentals with **zero** upper-pitch phase-vocoder ghost overtones and **zero** artificial low-shelf mud.
  - **Extended-Runtime Stability** — Integer/fractional lag separation prevents `float32` mantissa quantization crackle even after long sets past `5.8` minutes (`> 2^24` samples).
  - **High-Efficiency Pitch Tracking** — `8x` decimated (`6 kHz`) correlation search followed by `48 kHz` `±6`-sample fine alignment keeps hardware CPU load around `4.8%` (`28.1%` peak).

## Companion Box App

- **ITG DROP** `0.8.0` (`org.itg.drop-box`) — Recommended dedicated Box App featuring ITG boot splash, 9-segment instrument arc gauge, large **`GUITAR`** (cyan) / **`BASS`** (amber) header badge toggled via **550 ms upper-knob long-press** (click-misfire protected), dual rotary rings (`CLARITY` & `ATTACK`), `LATCH` / `MOMENT` footswitch control, crimson RGB LED feedback, persistent `app_store` settings, and external MIDI automation.

## Encoder controls (standalone module UI)

When opened directly inside a factory chain or standalone sound module slot (`BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`):

| Mode | Turn upper | Press upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- |
| **MODULE** | Select tile (`BYPASS` .. `MODE`) | Toggle edit focus | Adjust selected parameter | Toggle `ACTIVE ↔ BYPASS` | Reset selected parameter to default |

## Parameters

| Index | Name | Range | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0` | `BYPASS` | `0..1` (`ACTIVE` / `BYPASS`) | `0` (`ACTIVE`) | Zero-latency dry bypass with 3 ms clickless crossfade |
| `1` | `DROP STEP` | `0..8` (`-1` .. `-7`, `OCT`, `O+D`) | `2` (`-3`) | Polyphonic/bass down-shift step (`-1` to `-7` st, `-12 st`, or `-12 st + Dry`) |
| `2` | `CLARITY` | `0 – 100 %` (step `5%`) | `65 %` | **GUITAR**: 32-band Bark formant compensation (`~35 Hz – 15.5 kHz`)<br>**BASS**: `2.2 kHz` presence high-shelf (`0 dB` flat at default `65%`, `-3.5 .. +2.5 dB`) |
| `3` | `ATTACK` | `0 – 100 %` (step `5%`) | `80 %` | **GUITAR**: HF spectral-flux onset sync (`>= 3 kHz`)<br>**BASS**: Envelope-gated WSOLA splice hold across pick/slap attacks (`> 10%`) |
| `4` | `MODE` | `0..1` (`GUITAR` / `BASS`) | `0` (`GUITAR`) | Instrument profile (`GUITAR`: Dual-Band MR-STFT / `BASS`: 48 kHz WSOLA) with pop-free reset |

## Architecture Highlights (v0.8.0)

1. **Block-Size Invariance & Click-Free Transitions**:
   - Both `GUITAR` (`hb_phase` interleaving) and `BASS` (per-sample `process_bass_wsola`) execute sample-by-sample, achieving **`max_diff = 0`** across `64 / 17 / 1`-frame host blocks.
   - Switching `GUITAR ↔ BASS` runs `reset_for_mode_switch()` cleanly without heap allocation or byte-by-byte `memset()`.
2. **Compact `.rpk` & Static SRAM Layout**:
   - `state_size = 123,652 B` (pack meta) / `123,664 B` (`check`), `.rpk = 38,196 B` (`code_bytes = 37,596 B`, `64` relocations).
3. **Verified Hardware Performance (`Resona Box`, `firmware: 1.04`)**:
   - **Bass Mode (`BASS`, identical DSP before `0.8.0` version bump)**: `cpu_percent = 4.8%`, `peak_percent = 28.1%`, `fast_bytes = 169,600 B`, `psram_bytes = 47,024 B`, `fault = 0`, `tripped = false`.
   - **Extended-Runtime Stress Test (`verify_longrun.exe`, `20.6M` samples `> 2^24`, `-4` st on `E1`)**: Shifted `32.70 Hz = -26.97 dB`, non-harmonic bands `44–61 Hz = -75.19 dB` / `70–94 Hz = -75.28 dB`, `5–12 kHz` noise floor `-101.53 dB`.
   - **Guitar Mode Hardware Loopback (`GUITAR`, `[Realistic Guitar Mode]`)**: `-1` st `ASR = -63.48 dB` (`RTL = 15.42 ms`), `-3` st `ASR = -59.39 dB` (`RTL = 14.92 ms`), `-5` st `ASR = -65.41 dB` (`RTL = 16.60 ms`).

> Technical specifications: [`ITG_DROP_Algorithm_Specification_v0.8.0.md`](ITG_DROP_Algorithm_Specification_v0.8.0.md) (previous: [`v0.7.1`](ITG_DROP_Algorithm_Specification_v0.7.1.md), [`v0.7.0`](ITG_DROP_Algorithm_Specification_v0.7.0.md))

## Building, Checking & Deploying

```powershell
resona-lab check .
resona-lab pack build .
```

To deploy the built `.rpk` sound module (`build/org-itg-drop-dsp.rpk`) to a connected Resona Box preset slot while in safe mode:

```powershell
resona-lab app reboot --safe
resona-lab presets import --request '{\"preset\":44,\"path\":\"build\\\\org-itg-drop-dsp.rpk\",\"run\":true}'
```
