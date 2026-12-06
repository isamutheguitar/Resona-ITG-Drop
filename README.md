# ITG DROP (`v0.8.0`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="180" />
  <img src="box/images/screen.png" alt="ITG DROP Box App (GUITAR)" width="334" />
  <img src="box/images/screen_bass.png" alt="ITG DROP Box App (BASS)" width="334" />
</p>

Polyphonic & bass drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks, C++17).

> **v0.8.0 One-Line Summary**: Replaced Bass mode with a full-band 48 kHz pitch-synchronized WSOLA engine with integer/fractional lag separation and flat low-end response, eliminating upper dissonant ghost tones and extended-runtime high-frequency crackle while cutting Bass CPU load to ~4.8%.

## Release `v0.8.0` Highlights

- **Dedicated Full-Band `48 kHz` Pitch-Synchronized WSOLA for `BASS` Mode (`dsp/`, `org.itg.drop-dsp` `0.8.0`)**:
  - **Root-Cause Bass Clarity & Punch Fix**: Replaces `v0.7.1` `24 kHz` LF phase-vocoder STFT (`N = 2048, M = 256`) in `MODE_BASS` with `process_bass_wsola()`, eliminating non-harmonic upper ghost overtones on `E1` (`41.20 Hz`) / `B0` (`30.87 Hz`) while retaining natural low-end body (`15 Hz` 2nd-order Butterworth HPF, no artificial low-shelf boost).
  - **Extended-Runtime `float32` ULP Quantization Fix**: Separates integer delay (`d_int`) and fractional residual (`d_frac`) in `read_cubic_lag()`, eliminating `float32` 24-bit mantissa quantization crackle ("5–12 kHz ticking") after continuous play beyond `2^24` samples (`~5.8` min @ `48 kHz`). Tested past `20.6M` samples (`5–12 kHz = -101.53 dB`, non-harmonic bands `<= -75.19 dB`).
  - **Two-Stage Pitch-Sync Search & Splice Control (`bass_find_best_jump`)**: Searches an `8x` decimated (`6 kHz`, `550 Hz` LP pre-filtered) ring over `[200 .. cur_lag - 96]` @ `48 kHz` with `+2.5%` larger-period bias, refines at `48 kHz ±6` samples, and applies a `768`-sample (`16 ms`) Hann crossfade with `ATTACK`-gated transient splice hold (`attack_pct > 10%`) and optional `2.2 kHz` `CLARITY` high-shelf (`0 dB` flat at default `65%`).
  - **Compact Binary & Low Bass CPU**: Dropping duplicated `IsBass = true` MR-STFT instantiations shrinks `.rpk` size (`50,640 B → 38,196 B`, `code_bytes: 37,596 B`, `state_size: 123,652 B`), running Bass WSOLA on hardware (`firmware 1.04`) at **`4.8%` avg / `28.1%` peak CPU** with `0` faults.
- **`GUITAR` Mode Retained Untouched (`process_mode<false>()`)**:
  - Keeps the `v0.7.1` Hybrid Dual-Band MR-STFT (`LF < 375 Hz @ 24 kHz N=2048, Tukey r=1536` + `HF >= 375 Hz @ 48 kHz N=2048, Hann r=1792`, exact `597`-sample / `12.44 ms` latency, `dip_bloom: 0.05`, hardware ASR `-59.4 to -65.4 dB`).
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.8.0`)**:
  - Updated dependency & controller manifest (`box/resona.project.json`, `box/src/app.cpp`, `box/controller/manifest.json`) to `0.8.0` (keeping automatic fallback to other installed `org.itg.drop-dsp` versions), `550 ms` upper-knob long-press **`GUITAR ↔ BASS`** toggle, cyan/amber header mode badges, crimson active LED, `CLARITY`/`ATTACK` rings, `LATCH`/`MOMENT` bypass, ITG boot splash, persistent `DRP1` store, and MIDI PC/CC control.
- **Algorithm Specifications**:
  - [`ITG_DROP_Algorithm_Specification_v0.8.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.0.md) (Bass 48 kHz WSOLA engine, ULP lag fix, stress tests, and device telemetry)
  - [`ITG_DROP_Algorithm_Specification_v0.7.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.1.md) (`v0.7.1` dual-band transient fix & Guitar Analyzer loopback results)
  - [`ITG_DROP_Algorithm_Specification_v0.7.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.0.md) (`v0.7.0` baseline specification)

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec | `0.8.0` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.8.0` |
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
