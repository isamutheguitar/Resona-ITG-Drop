# ITG DROP (`v0.8.1`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="180" />
  <img src="box/images/screen.png" alt="ITG DROP Box App (GUITAR)" width="334" />
  <img src="box/images/screen_bass.png" alt="ITG DROP Box App (BASS)" width="334" />
</p>

Polyphonic & bass drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks, C++17).

> **v0.8.1 One-Line Summary**: Eliminates Bass-mode WSOLA latency drift (`42.23 ms → ~5.8 ms` impulse / `~14–17 ms` playing RTL) via `128`-sample silence/attack hold, fixed `env_slow` tracking, earliest-`1*T` correlation-gated splicing, and an `8 ms` Hann crossfade while preserving `v0.8.0`'s clean low end and crackle-free extended runtime.

## Release `v0.8.1` Highlights

- **Low-Latency Fix for `BASS` 48 kHz Pitch-Synchronized WSOLA (`dsp/`, `org.itg.drop-dsp` `0.8.1`)**:
  - **Root-Cause Latency Fix (`42.23 ms → ~5.8–8.3 ms` Impulse / `~14–17 ms` Playing RTL)**:
    - Holds `lag` cleanly at `kBassIdleLag = 128` samples (`2.67 ms` DSP) during silence (`~5.8–8.3 ms` est. HW RTL on impulse/note onset) with smooth crossfade return after `1440` silent samples.
    - Fixes `bass.env_slow` so it tracks `bass.env_fast` cleanly instead of `E[|x|]`, ending the bug where `transient_rising` stayed permanently active on sustained harmonics and pushed latency to `2200` samples (`45.8 ms`).
    - Removes `+2.5%` larger-period bias and introduces dual-stage correlation-gated triggering (`16 ms` `6 kHz` `>= 0.93` + `48 kHz` `384`-sample verify `>= 0.90`, no `sqrtf`), resetting immediately back to `~24` samples at `1 * T` (`avg = 11.62 ms` DSP @ `-1 st`, `14.03 ms` DSP @ `-4 st` on real bass).
    - Shortens Hann splice crossfade (`768 → 384` samples = `8.0 ms`) and aligns `O+D` dry delay to `597` samples (`12.44 ms`).
  - **Retains All `v0.8.0` Audio Fixes**: Ghost-free `E1`/`B0` low end (`-50.3 to -52.2 dB` ghost bands, flat low-end response with zero artificial low-shelf boost) and integer/fractional Hermite lag separation (`5–12 kHz = -101.53 dB` past `20.6M` samples `> 2^24`).
- **`GUITAR` Mode Retained Untouched (`process_mode<false>()`)**:
  - Keeps the `v0.7.1` Hybrid Dual-Band MR-STFT (`LF < 375 Hz @ 24 kHz N=2048, Tukey r=1536` + `HF >= 375 Hz @ 48 kHz N=2048, Hann r=1792`, exact `597`-sample / `12.44 ms` latency, `dip_bloom: 0.05`, hardware ASR `-59.4 to -65.4 dB`, Resona Box `49.5%` avg / `51.3%` peak CPU).
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.8.1`)**:
  - Updated dependency & controller manifest (`box/resona.project.json`, `box/src/app.cpp`, `box/controller/manifest.json`) to `0.8.1`, `550 ms` upper-knob long-press **`GUITAR ↔ BASS`** toggle, cyan/amber header mode badges, crimson active LED, `CLARITY`/`ATTACK` rings, `LATCH`/`MOMENT` bypass, ITG boot splash, persistent `DRP1` store, and MIDI PC/CC control.
- **Algorithm Specifications**:
  - [`ITG_DROP_Algorithm_Specification_v0.8.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.1.md) (Bass low-latency fix, envelope bug root cause, impulse & real-bass RTL measurements)
  - [`ITG_DROP_Algorithm_Specification_v0.8.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.8.0.md) (`v0.8.0` Bass 48 kHz WSOLA engine & ULP lag fix)
  - [`ITG_DROP_Algorithm_Specification_v0.7.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.1.md) (`v0.7.1` dual-band transient fix & Guitar Analyzer loopback results)
  - [`ITG_DROP_Algorithm_Specification_v0.7.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.0.md) (`v0.7.0` baseline specification)

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec | `0.8.1` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.8.1` |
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
