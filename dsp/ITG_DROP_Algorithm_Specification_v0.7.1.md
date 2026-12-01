# ITG DROP Algorithm Specification v0.7.1

- **Project**: `ITG DROP DSP` (`org.itg.drop-dsp`) & `ITG DROP` Box App (`org.itg.drop-box`)
- **Version**: `0.7.1`
- **Target Platform**: LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`, `48 kHz` / `64 frames` per block, `period = 5333 ticks`, `80% budget = 4266 ticks`, Resona SDK 1.0.0, `-std=c++17 -fno-exceptions -fno-rtti`)
- **License**: GNU General Public License v3.0 (GPL-3.0)

---

## 1. Overview & Motivation (`v0.7.0` → `v0.7.1`)

While `v0.7.0` resolved polyphonic low-end chord mud (`N = 4096, 11.72 Hz/bin`) and sweep vertical stripes (`200–350 Hz` $C^1$ lowest-peak skirt fade + sidelobe suppression), real-guitar riff testing revealed **auditory temporal smearing / a subtle short-delay double-attack sensation** when engaged:

1. **Physical Root Cause (Observed on Dry vs `N = 4096` Riff Onsets)**:
   - With `N = 4096` (`85.3 ms`) Tukey-Hann (`r = 3072`), the analysis window centroid lags the synthesis window `[3584..4095]` by `~20–25 ms`, and peak-locking across `>= 400 Hz` pick transients scatters broadband impulse phase.
   - Measured `2 ms` RMS onset envelopes showed initial attack suppression (`0.53–0.64`), an early post-attack dip (`0.46–0.77` around `+8 ms`), and a delayed secondary bloom (`0.87–1.21` at `+20–32 ms`), yielding `avg_dip_bloom = 0.35` (vs `~0.04` dry).
   - Reducing the entire DSP to single-band `N = 2048` eliminates the smear (`dip_bloom = 0.06`), but collapses low-end chords (`E2+B2` power-chord SNR drops `37.95 → 6.38 dB`).

2. **`v0.7.1` Solution — C++17 Hybrid Dual-Band MR-STFT Architecture**:
   - **LF Band (`< 375 Hz`, `24 kHz` via 2x Halfband)**: `N = 2048, H = 64, M = 256` keeps exact `11.72 Hz/bin` bin spacing below `375 Hz` (`k < 32`), preserving full polyphonic low-end chord clarity and `B0` / `E1` bass fundamentals.
   - **HF Band (`>= 375 Hz`, `48 kHz` native)**: `N = 2048, H = 128, M = 512` with **`Hann (r = 1792)`** shortens the effective transient window to `42.7 ms`, eliminating the `+8 ms` dip / `+20–32 ms` bloom (`dip_bloom: 0.35 → 0.05`) while improving high-chord separation (`+5.1 dB`) and reducing hardware DSP CPU.

---

## 2. Dual-Band DSP Parameters & Sample-Aligned Latency

| Parameter / Stage | **LF Band (`< 375 Hz`)** | **HF Band (`>= 375 Hz`)** | Notes |
| --- | --- | --- | --- |
| Sample Rate / Rate Conversion | `24,000 Hz` (23-tap Blackman-Harris Halfband `down2`/`up2`) | `48,000 Hz` native | Causal `hb_phase` interleaving (bit-invariant across `1 / 17 / 64` frames) |
| Input Subsonic HPF | 2nd-order Butterworth `@ 24 kHz` (`45 Hz` Guitar / `22 Hz` Bass) | 2nd-order Butterworth `@ 48 kHz` (`45 Hz` Guitar / `22 Hz` Bass) | Independent band DC/subsonic isolation |
| FFT Length (`N`) / Core | `2048` (`Δf = 11.72 Hz/bin`), Radix-`(4,4,4,4,4)` | `2048` (`Δf = 23.44 Hz/bin`), Radix-`(4,4,4,4,4)` | Shared `1024`-complex FFT kernel & work buffers |
| Analysis Window (`wa`) | Guitar: Tukey-Hann `r = 1536` / Bass: Hann `r = 1920` | Both modes: Hann `r = 1792` | Separate precomputed tables (`0` trig on mode switch) |
| Hop (`H`) / Synthesis (`M`) | `H = 64`, `M = 256` (`4.0x` COLA) | `H = 128`, `M = 512` (`4.0x` COLA) | Same `375 Hz` frame rate; Stage 0 (`H/2`), Stage 1 (`H`) |
| Crossover & Guard | `k < 32` (`< 375.0 Hz`), peaks `k >= 2` | `k >= 16` (`>= 375.0 Hz`), unpacks `mag[2..]` & peaks `k >= 12` | `mag[11]` continuity prevents left-wall false peak at `281 Hz` |
| Bandwidth (`kSpecMax`) | `40` bins (`<= 469 Hz`, cutoff `< 375 Hz`) | Guitar: `512` (`12.00 kHz`), Bass: `340` (`~7.97 kHz`) | Same output cutoff (`12.00 kHz * α` / `7.97 kHz * α`) |
| `CLARITY` Boundary Guard | Updates Bark bands strictly `<= 32` (`b <= 4`) | Updates Bark bands strictly `>= 16` (`b >= 6`) | Smoothly interpolates crossover band `b = 5` without empty-bin over-boost |
| **Latency Alignment (`48 kHz`)** | `LF STFT (574) + HB Down/Up Causal (23) = 597 samples` | `HF STFT (575) + kHbDelay48k (22) = 597 samples` | **Exact `597` samples (`12.44 ms`)**; `dry_ring` (`O+D`) aligned to `597` |

---

## 3. Verified Measurements (`v0.7.0` → `v0.7.1`)

### A. Offline Real-Guitar Transient, Chord & ASR Comparison (`DROP = -2 st`)

| Metric | `v0.7.0` (`cur_4096`) | `v0.7.1` (Dual-Band) | Delta |
| --- | --- | --- | --- |
| **Pick-Onset Dip/Bloom (`dip_bloom`)** | `0.35` | **`0.05`** (`~7x` crisper) | **`-0.30`** (double-hit resolved) |
| **Power Chord (`E2+B2+E3+B3`) 16k SNR** | `37.95 dB` | **`38.33 dB`** | `+0.38 dB` |
| **Open `Em` 16k SNR** | `36.68 dB` | **`35.93 dB`** | `-0.75 dB` |
| **`Amaj` 16k SNR** | `41.04 dB` | **`40.09 dB`** | `-0.95 dB` |
| **High Chord (`G4–G5`) 16k SNR** | `29.90 dB` | **`35.03 dB`** | **`+5.13 dB`** |
| **Low-Band Sweep Alias (`200–270 Hz`, `20–115 Hz`)** | `-71.7 dB` | **`-70.6 dB`** | Maintained |
| **Full Sweep ASR (`200–9000 Hz`)** | `-42.28 dB` | **`-42.26 dB`** | Maintained |
| **Block-Size Invariance (`64 / 17 / 1`)** | — | **`0.00e+00`** | Bit-identical |

### B. Resona Box Hardware & Loopback Analyzer (`unit: 3160046836`, `firmware: 1.04`)

- **Memory Footprint**:
  - `state_size`: **`102,044 B`** (`102,056 B` check) vs `120,772 B` in `v0.7.0` (**`-18.7 KB`**)
  - `fast_bytes`: **`160,384 B`** vs `164,992 B` in `v0.7.0` (**`-4.6 KB`**; `236 / 491 KiB free`)
  - `code_bytes`: **`50,040 B`** (pack meta) / **`50,048 B`** (device), `psram_bytes: 59,468 B`, `.rpk`: `50,640 B`
- **Live Box App CPU (`org.itg.drop-box`, `64 frames @ 48 kHz`, `period = 5333 ticks`)**:
  - `last_ticks`: **`2493–2673`** (**`46.7%–50.1%`**, vs `61.4%` in `v0.7.0`)
  - `peak_ticks`: **`2788–2793`** (**`52.3%–52.4%`**, vs `75.9%` in `v0.7.0`)
  - `faults = 0`, `tripped = false`, whole-chain `Audio 58.1%` (vs `72.4%`)
- **Hardware Analyzer Loopback (`ITG-DROP(GUITAR)`, `[Realistic Guitar Mode]`)**:
  - **`-1` st**: **`ASR Score = -63.48 dB`** (`v0.7.0` `-58.22 dB`, **`+5.26 dB` cleaner**), `RTL = 15.42 ms (740 samples)`
  - **`-3` st**: **`ASR Score = -59.39 dB`**, `RTL = 14.92 ms (716 samples)`
  - **`-5` st**: **`ASR Score = -65.41 dB`**, `RTL = 16.60 ms (797 samples)`
