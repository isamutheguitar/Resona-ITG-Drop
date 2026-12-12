# ITG DROP (`v0.8.5`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="180" />
  <img src="box/images/screen_bass.png" alt="ITG DROP Box App (TIGHT, default)" width="334" />
  <img src="box/images/screen.png" alt="ITG DROP Box App (SMOOTH)" width="334" />
</p>

Polyphonic & bass drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks, C++17).

> **v0.8.5 One-Line Summary**: Sets **`TIGHT`** (Low-CPU / Low-Latency WSOLA) as the default voicing mode across both the Sound Module (`org.itg.drop-dsp`) and Box App (`org.itg.drop-box`), while keeping **`SMOOTH`** (Dual-Band MR-STFT) one long-press or toggle away.

## Release `v0.8.5` / `v0.8.3` / `v0.8.2` Highlights

- **`TIGHT` Default Mode (`v0.8.5`)**:
  - Both `org.itg.drop-dsp` (`MODE = 1`) and `org.itg.drop-box` (`inst_mode = MODE_BASS`) now default to **`TIGHT`** out of the box for immediate low-latency response (`~5.8–8.3 ms` impulse / `~14–17 ms` playing RTL) and low CPU usage; switch to **`SMOOTH`** anytime via `550 ms` upper-knob long-press (`box/`) or parameter `MODE = 0` (`dsp/`).

- **`SMOOTH` ↔ `TIGHT` Instrument-Agnostic Mode Labels (`v0.8.3`)**:
  - **`SMOOTH`** (Dual-Band MR-STFT, cyan pill): Polyphonic chord clarity (`ASR -59.4 to -65.4 dB`, fixed `597`-sample / `12.44 ms` DSP latency).
  - **`TIGHT`** (Low-CPU / Low-Latency WSOLA, amber pill): Ultra-fast pick response (`~5.8–8.3 ms` impulse / `~14–17 ms` playing RTL), `20 Hz` flat low end, and `4.5%` avg / `14.9%` peak CPU.
- **Division-Free Low-CPU & Low-Latency `TIGHT` (WSOLA) (`dsp/`, `org.itg.drop-dsp`)**:
  - **Eliminates Hardware Block Overruns (`93.5%+ fault → 4.5% avg / 14.9% peak CPU, faults: 0`)**: Removes all `~200` `fdiv.s` instructions inside `bass_find_best_jump()` via cross-multiplication (`d2 * best_den > best_num * c_en`), cuts coarse correlation taps to stride-2 `48` taps across `16 ms`, uses stride-2 `32`-tap fine alignment + stride-4 `96`-tap verification, and enforces `cooldown = 96/128` (`<= 1` probe per `64`-frame block).
  - **Retains All `v0.8.1` Latency & `v0.8.0` Audio Fixes**:
    - `128`-sample silence/attack hold (`~5.8–8.3 ms` impulse RTL vs `42.23 ms` in `v0.8.0`), fixed `env_slow` tracking, and earliest-`1*T` dual-gate reset (`avg = 11.64 ms` DSP @ `-1 st`, `14.09 ms` DSP @ `-4 st` on real bass).
    - Ghost-free `E1`/`B0` low end (`-53.22 dB` / `-52.04 dB` ghost bands, flat low-end response with zero artificial low-shelf boost) and integer/fractional Hermite lag separation (`5–12 kHz = -101.45 dB` past `20.6M` samples `> 2^24`).
- **`SMOOTH` Mode (Dual-Band MR-STFT, `process_mode<false>()`)**:
  - Keeps the `v0.7.1` Hybrid Dual-Band MR-STFT (`LF < 375 Hz @ 24 kHz N=2048, Tukey r=1536` + `HF >= 375 Hz @ 48 kHz N=2048, Hann r=1792`, exact `597`-sample / `12.44 ms` latency, `dip_bloom: 0.05`, hardware ASR `-59.4 to -65.4 dB`).
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.8.5`)**:
  - Updated dependency & controller manifest (`box/resona.project.json`, `box/src/app.cpp`, `box/controller/manifest.json`) to `0.8.5`, `TIGHT` default mode (`550 ms` upper-knob long-press **`SMOOTH ↔ TIGHT`** toggle), cyan/amber header mode badges, crimson active LED, `CLARITY`/`ATTACK` rings, `LATCH`/`MOMENT` bypass, ITG boot splash, persistent `DRP1` store, and MIDI PC/CC control.
- **Algorithm Specifications**:
  - [`ITG_DROP_Algorithm_Specification_v0.8.2.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.2.md) (division-free Bass WSOLA CPU overrun fix & live device `4.5% / 14.9%` CPU telemetry)
  - [`ITG_DROP_Algorithm_Specification_v0.8.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.1.md) (`v0.8.1` low-latency WSOLA fix)
  - [`ITG_DROP_Algorithm_Specification_v0.8.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.0.md) (`v0.8.0` Bass 48 kHz WSOLA engine & ULP lag fix)
  - [`ITG_DROP_Algorithm_Specification_v0.7.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.1.md) (`v0.7.1` dual-band transient fix & Guitar Analyzer loopback results)

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec | `0.8.5` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.8.5` |
| [`LICENSE`](LICENSE) | GNU General Public License v3.0 (`GPL-3.0-or-later`) | — |

## Build & Verify (from source)

Requires **LIVTRA Creator Lab** (`resona-lab`):

```powershell
# Verify & build Sound Module RPK
cd dsp
resona-lab check .
resona-lab pack build .

# Build Box App RPK
cd ..\box
resona-lab app build .
```

## License

Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`). See [`LICENSE`](LICENSE).
