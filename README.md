# ITG DROP (`v0.7.1`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="180" />
  <img src="box/images/screen.png" alt="ITG DROP Box App (GUITAR)" width="334" />
  <img src="box/images/screen_bass.png" alt="ITG DROP Box App (BASS)" width="334" />
</p>

Polyphonic drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks, C++17).

## Release `v0.7.1` Highlights

- **C++17 Hybrid Dual-Band MR-STFT Architecture (`dsp/`, `org.itg.drop-dsp` `0.7.1`)**:
  - **Root-Cause Transient Fix**: Eliminates the subtle "short-delay / temporal smear" double-attack (`+8 ms` post-attack dip followed by `+20–32 ms` secondary bloom, `dip_bloom: 0.35 → 0.05`) caused by full-band `N = 4096` (`85.3 ms`) window centroid lag and broadband pick phase scattering.
  - **LF Band (`< 375 Hz`, `24 kHz` via 23-tap Blackman-Harris Halfband FIR, `N = 2048, H = 64, M = 256`, `11.72 Hz/bin`)**: Retains full `N = 4096`-equivalent bin resolution below `375 Hz`, preserving polyphonic low-end chord clarity (`Epow 38.33 dB`, `Emin 35.93 dB`, `Amaj 40.09 dB`) and sub-50 Hz bass fundamentals (`B0 = 30.87 Hz → 26.00 Hz`, `E1 = 41.20 Hz → 34.75 Hz`).
  - **HF Band (`>= 375 Hz`, `48 kHz` native, `N = 2048, H = 128, M = 512`, `Hann r = 1792`, `23.44 Hz/bin`)**: Shortens transient response across `0.375–12.00 kHz` (`GUITAR`) / `0.375–7.97 kHz` (`BASS`), delivering crisp pick onsets, **`+5.1 dB`** cleaner high-register chord separation (`G4–G5: 29.90 → 35.03 dB`), and cleaner aliasing floors (`-59.4 to -65.4 dB` hardware ASR).
  - **Unified `N = 2048` Radix-`(4,4,4,4,4)` Core & Exact Sample Alignment**: Shares FFT workspace and twiddle/window tables cleanly between bands (`state_size = 102,044 B`, `fast_bytes = 160,384 B`, `-4.6 KB` vs `v0.7.0`), aligns `LF`/`HF`/`O+D` dry compensation to **exact `597` samples (`12.44 ms @ 48 kHz`)**, operates sample-by-sample with bit-exact block-size invariance (`64 / 17 / 1` frames), and cuts live Box App CPU load from **`61.4%` (`75.9%` peak) → `46.7%–50.1%` (`52.3%–52.4%` peak)**.
  - **Verified Hardware Analyzer Loopback (`GUITAR`, `[Realistic Guitar Mode]`)**:
    - `-1` st: **`ASR Score = -63.48 dB`** (`v0.7.0` `-58.22 dB`, **`+5.26 dB` improvement**), `RTL = 15.42 ms (740 samples)`
    - `-3` st: **`ASR Score = -59.39 dB`**, `RTL = 14.92 ms (716 samples)`
    - `-5` st: **`ASR Score = -65.41 dB`**, `RTL = 16.60 ms (797 samples)`
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.7.1`)**:
  - Updated dependency & manifest metadata to `0.7.1` (retaining automatic fallback to other installed `org.itg.drop-dsp` versions), 550 ms upper-knob long-press **`GUITAR ↔ BASS`** toggle, cyan/amber header mode badges, crimson active LED, `CLARITY`/`ATTACK` rings, `LATCH`/`MOMENT` bypass, ITG boot splash, persistent `DRP1` store, and MIDI PC/CC control.
- **Algorithm Specifications**:
  - [`ITG_DROP_Algorithm_Specification_v0.7.1.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.1.md) (dual-band transient fix, memory/CPU telemetry, and Analyzer loopback results)
  - [`ITG_DROP_Algorithm_Specification_v0.7.0.md`](dsp/ITG_DROP_Algorithm_Specification_v0.7.0.md) (`v0.7.0` baseline specification)

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec | `0.7.1` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.7.1` |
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
