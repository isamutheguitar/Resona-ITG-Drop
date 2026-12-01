# ITG DROP (`v0.7.0`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="180" />
  <img src="box/images/screen.png" alt="ITG DROP Box App (GUITAR)" width="334" />
  <img src="box/images/screen_bass.png" alt="ITG DROP Box App (BASS)" width="334" />
</p>

Polyphonic drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks, C++17).

## Release `v0.7.0` Highlights

- **C++17 Templated Unified `N = 4096` Engine (`dsp/`, `org.itg.drop-dsp` `0.7.0`)**:
  - `template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>` block-entry dispatch (`if constexpr`) with **zero per-sample branches** and **zero heap allocation** (`state_size = 129,088 B`, `.rpk = 20,700 B`, `code_used = 20,224 B`).
  - **Identical `575`-sample (`11.98 ms`) nominal DSP latency** (`H = 128`, `4.0x` COLA, `M = 512`) in both modes via fused constant-twiddle Radix-`4+4` (`16`-pt) + register-resident Radix-`8` (`128`-pt) `Palindromic Radix-(4,4,8,4,4)` FFT and fused unpack/magnitude scan.
  - **`GUITAR` Mode (`MODE = 0`)**: Native `N = 4096` (`11.72 Hz/bin`), **Tukey-Hann (`r = 3072`)** window, **`45 Hz` Butterworth HPF**, `9.00 kHz` (`768`-bin) bandwidth, `64`-peak budget, `k >= 52` (`609 Hz`) shallow-valley merge threshold, and `roi_s >= p - 3` low-skirt protection — eliminating polyphonic low-end chord mud (`-0.02 dB → +21.12 dB` power-chord low-band SNR).
  - **`BASS` Mode (`MODE = 1`)**: Native `N = 4096` (`11.72 Hz/bin`), **Hann (`r = 3840`)** window, **`22 Hz` Butterworth HPF** for 5-string `B0` (`30.87 Hz`) / 4-string `E1` (`41.20 Hz`), `~7.97 kHz` (`680`-bin) bandwidth, `48`-peak budget, and `k >= 30` (`351 Hz`) shallow-valley chirp merge (BASS loopback ASR `-66.41 / -62.44 / -61.32 dB`, RTL `14.90 / 16.44 / 16.81 ms`).
  - **Click-Free Mode Switch**: Lightweight `O(M)` `ola_ring` clearing (`zero_floats`), 2-hop `mode_warmup`, and 3 ms smooth fade-in.
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.7.0`)**:
  - **Upper Knob (`SELECTOR`) 550 ms Long-Press Toggle**: Switches **`GUITAR` ↔ `BASS`** immediately with release-click misfire suppression and automatic `app_store` persistence (`DRP1`).
  - **High-Visibility Header Mode Badge**: Enlarged `2x` pill badge — **Cyan (`GUITAR`)** vs **Amber (`BASS`)** — alongside `ITG DROP`, crimson active LED, `CLARITY`/`ATTACK` rotary rings, `LATCH`/`MOMENT` bypass, ITG boot splash (`itg_splash.h`), and MIDI PC/CC automation.
- **Algorithm Specification**:
  - [ITG_DROP_Algorithm_Specification_v0.7.0.md](dsp/ITG_DROP_Algorithm_Specification_v0.7.0.md) (architecture, C++17 optimization, memory footprint, chord clarity, and hardware benchmarks).

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec | `0.7.0` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.7.0` |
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
