# ITG DROP Algorithm Specification v0.7.0

- **Project**: `ITG DROP DSP` (`org.itg.drop-dsp`) & `ITG DROP` Box App (`org.itg.drop-box`)
- **Version**: `0.7.0`
- **Target Platform**: LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`, `48 kHz` / `64 frames` per block, `period = 5333 ticks`, `80% budget = 4266 ticks`, Resona SDK 1.0.0, `-std=c++17 -fno-exceptions -fno-rtti`)
- **License**: GNU General Public License v3.0 (GPL-3.0)

---

## 1. Overview & Motivation (`v0.6.0` → `v0.7.0`)

`ITG DROP v0.6.0` provided a `48 kHz` native hybrid MR-STFT polyphonic drop shifter (`N = 2048, H = 128, M = 512`, `Δf = 23.44 Hz`, `35 Hz` HPF). While single-note tracking was clean, two structural limitations appeared when pushing low-end and polyphonic clarity:
1. Sub-50 Hz bass fundamentals (`E1 = 41.20 Hz`, `B0 = 30.87 Hz`) lacked bin resolution at `23.44 Hz/bin` and rolled off below `bin 2` (`46.88 Hz`).
2. Overlapping guitar chord intervals (such as `E2` ~`82.4 Hz` + `B2` ~`123.5 Hz`, only `~1.86` bins apart at `N = 2048`) leaked across asymmetric window sidelobes (`-15.4 dB` at `43 Hz`), causing peak merging (`stage_n_peaks` drops), fundamental collapse (`-15.1 dB`), and `+12 to +19 dB` low-end intermodulation mud (`-0.02 dB` SNR on power chords).

`v0.7.0` introduces a **C++17 templated unified `N = 4096` dual-mode architecture** (`template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>`) selectable in real time via `P_MODE` (`GUITAR` / `BASS`) and a **550 ms upper-knob long-press** on the companion Box App:

1. **`GUITAR` Mode (`MODE = 0`)**: Upgrades guitar to native `N = 4096, H = 128, M = 512` (`11.72 Hz/bin`), paired with a **Tukey-Hann (`r = 3072`)** analysis window, **`45 Hz` HPF**, `9.00 kHz` (`768`-bin) bandwidth, `64`-peak cap, `k >= 52` (`>= 609 Hz`) chirp merge floor, and `roi_s >= p - 3` low-skirt protection — eliminating chord mud (`-0.02 dB → +21.12 dB` power-chord SNR) at the exact same `11.98 ms` DSP delay.
2. **`BASS` Mode (`MODE = 1`)**: Uses `N = 4096, H = 128, M = 512` (`Δf = 11.72 Hz/bin`), **`Hann (r = 3840)`** window, **`22 Hz` HPF**, `~7.97 kHz` (`680`-bin) bandwidth, `48`-peak cap, and `k >= 30` (`>= 351 Hz`) shallow-valley chirp peak merging.

---

## 2. Templated DSP Parameters & Theoretical Latency

| Specification | `GUITAR` Mode (`MODE_GUITAR = 0`) | `BASS` Mode (`MODE_BASS = 1`) | Notes |
| --- | --- | --- | --- |
| Template Instantiation | `process_mode<false, 4096u, 128u, 512u>` | `process_mode<true, 4096u, 128u, 512u>` | Dispatched once per block in `DropDsp::process()` |
| Sample Rate / Block Size | `48,000 Hz` / `64 samples` | `48,000 Hz` / `64 samples` | Zero per-sample mode branches in audio loop |
| FFT Length (`N`) | **`4096` (`Δf = 11.72 Hz/bin`)** | **`4096` (`Δf = 11.72 Hz/bin`)** | 2x frequency resolution for polyphonic chords & `E1`/`B0` |
| Analysis Window (`wa`) | **Tukey-Hann (`r = 3072`, tail `256`)** | **Hann (`r = 3840`, tail `256`)** | Tukey plateau improves tight-3rd chord separation |
| Hop Size (`H`) | `128` (`2.67 ms`, `375 Hz` rate) | `128` (`2.67 ms`, `375 Hz` rate) | **`4.0x` COLA (75% overlap)** suppresses AM sidebands |
| Synthesis / Lookahead Window (`M`) | `512` (`10.67 ms`) | `512` (`10.67 ms`) | Identical synthesis tail (`kWaTail = 256`) |
| Pipeline Stages | 2 stages (`hop = 64, 128`) | 2 stages (`hop = 64, 128`) | `Stage 0` (`64`): Window + FFT + Fused Unpack/Mag + Peaks + Phase Lock<br>`Stage 1` (`128`): Scatter + Clarity + Pack + IFFT + OLA |
| **Theoretical DSP Latency** | **`575 samples` (`11.98 ms`)** | **`575 samples` (`11.98 ms`)** | `(M - 1) + 64 = 511 + 64 = 575` samples in both modes |
| Subsonic Input HPF (2nd-order Butterworth) | **`45 Hz`** | **`22 Hz`** | Guitar cleans sub-45 Hz thump; Bass preserves `B0` (`30.87 Hz`) |
| Analysis / Output Bandwidth (`kSpecMax`) | `768 bins` (`9.00 kHz`) | `680 bins` (`~7.97 kHz`) | Covers full instrument harmonics within RISC-V budget |
| Peak Budget / Rel Floor / Merge Threshold | `64 peaks` / `3e-3` / `k >= 52` (`609 Hz`) | `48 peaks` / `5e-3` / `k >= 30` (`351 Hz`) | Protects guitar 100–600 Hz voicings vs bass sweep anti-split |
| Clarity 32-Band Bark Scope | `~35 Hz – 7.73 kHz` (`bin 3..660`+) | `~35 Hz – 7.73 kHz` (`bin 3..660`) | Shared 32-band Bark curve with high-band tail |

---

## 3. DSP Optimizations for Real-Time `N = 4096, H = 128` on RISC-V

Running `N = 4096` at `H = 128` (`375 frames/s`, 2 blocks per frame) well inside `4266 budget ticks / 5333 period ticks` without relaxing hop overlap (`H=256` introduced `-16 to -42 dB` `187.5 Hz` AM sidebands) uses the following optimizations in [`src/DropDsp.cpp`](src/DropDsp.cpp):

1. **FFT Fusion & Palindromic Radix-`(4, 4, 8, 4, 4)` (`2048`-pt Complex Core)**:
   - `radix4_4_16_fused_stage()`: Combines Stage 1 (`len=4`) and Stage 2 (`len=16`) in registers using compile-time trigonometric constants (`cos(pi/8)`, `sin(pi/8)`, `sqrt(0.5)`).
   - `radix8_len128_stage()`: Fuses the middle three Radix-2 stages (`len = 32, 64, 128`) into a single register-resident Radix-8 pass, cutting memory traffic across `out_re`/`out_im` from 7 passes to 5 passes.
2. **Fused Unpack + Magnitude Scan & Symmetric Shortcutting**:
   - `run_stage1_peaks()` fuses Real-FFT complex unpack with `fast_hypot_l1` magnitude and HF flux accumulation in a single loop over `k = 1..kOutZeroLen-1`, eliminating a redundant buffer pass.
   - `kOutZeroLen <= kHalfN / 2` (`776 / 688 <= 1024`) skips guaranteed-zero high-frequency symmetric pairs via `if constexpr`.
   - Removal of the 12 kHz `lo_guide` side-FFT and per-sample biquad LPF saves ~`7 KB` SRAM and reduces per-block overhead.
3. **Peak Isolation, Low-Skirt Cap & Slim Phase Propagation**:
   - **Lowest-Peak ROI Cap**: For `pi == 0` and `p > 5`, `roi_s` clamps to `>= p - 3` so sub-fundamental window skirts (`23–47 Hz`) are not scattered below low guitar chords while preserving Bass `E1`/`B0` (`p <= 5`).
   - **Neighborhood Phase Propagation**: Propagates `synth_angle` across `[p-1..p+1]`, halving `fast_atan2f` calls in the `hop = 64` block (`peak_ticks: 4014 → 3864`).
4. **Click-Free Mode Switch & Avoidance of SDK `memset`**:
   - `reset_for_mode_switch()` uses `zero_floats()` (tagged `optimize("no-tree-loop-distribute-patterns")`) on `ola_ring`, resets IIR/flux state, arms a 3 ms crossfade (`bypass_fade = 0.0f`), and sets `mode_warmup = 2u`.

---

## 4. Static Memory Footprint (`v0.6.0` vs `v0.7.0`)

All DSP buffers live statically inside `DropDsp` (no heap allocation):

| Metric | `v0.6.0` (Guitar only) | `v0.7.0` (Final Unified `N=4096`) | Delta |
| --- | --- | --- | --- |
| Sound Module `state_size` (pack meta) | `94,776 B` | **`129,088 B`** | **`+34,312 B` (`+33.5 KB`)** |
| Device Fast SRAM (`fast_bytes` total) | — | **`157,568 B`** (`245,348 B` free of `503,468 B`) | Fits DTCM/Fast SRAM comfortably |
| Device PSRAM (`psram_bytes`) | — | **`29,528 B`** | — |
| `.rpk` / Device Code Size | `15,340 B` | **`20,700 B`** (`code_used: 20,224 B`, 64 relocs) | `+5,360 B` |
| Box App `.rpk` / `state_size` | `22,740 B` / `80 B` | **`22,892 B`** / `80 B` (`image: 22,704 B`) | `0 B` state increase (`reserved[5]` -> `reserved[4] + inst_mode`) |

Major static layout changes in `DropDsp` (`+34.3 KB` net vs `v0.6.0`):
- Shared `in_ring[4096]` (`+8 KB`), `spec_buf_re/im[2][776]` (`+1.4 KB` vs `[2][688]`), `out_re/im[2048]` (`+8 KB`), `mag_buf[2][772]` + `synth_angle[772]` (`+0.7 KB`), shared `twid_cos[4096]` (`+8 KB`, `twid_sin` via `-N/4` offset saving `16 KB`), `wa_guitar[4096]` + `wa_bass[4096]` + `ws_*[512]` (`+16 KB`), shared `bitrev_4096[2048]` (`+2 KB` vs `bitrev_guitar[1024]`), minus removed `12 kHz lo_guide` arrays (`~-7 KB`).

---

## 5. Companion Box App Operation & UI (`org.itg.drop-box v0.7.0`)

Implemented in [`../itg_drop_box/src/app.cpp`](../itg_drop_box/src/app.cpp):

- **Upper Knob (`SELECTOR`, `EV_KEY key=0` / `RESONA_APP_EV_KEY`) Long-Press State Machine**:
  - **Press (`value = 1`)**: Starts single-shot `550 ms` platform timer (`kTimerSelLongId`), clears `sel_long_handled`.
  - **Hold Timeout (`>= 550 ms`)**: Toggles `inst_mode` (`MODE_GUITAR ↔ MODE_BASS`), pushes `P_MODE` to `org.itg.drop-dsp`, marks `app_store` dirty, updates the header badge immediately, and sets `sel_long_handled = true` + `sel_suppress_click = true`.
  - **Release (`value = 0`)**: Stops timer. Only if `!sel_long_handled`, cycles adjustment focus (`CLARITY → ATTACK → SW MODE`); if a trailing `RESONA_EVENT_CLICK` fires after long-press handling, `sel_suppress_click` consumes it cleanly so short-click focus switching **never misfires**.
- **Header Mode Badge (`320 x 172` RGB565)**:
  - Enlarged `2x` pill badge (`x=114, y=2, w=96, h=22, r=11`) in the top bar: Cyan (`COL_CYAN = RESONA_RGB(0, 195, 235)`) with dark `GUITAR` label vs Amber (`COL_AMBER = RESONA_RGB(255, 176, 20)`) with dark `BASS` label.
- **Persistence (`DropStore`, `'DRP1'`, `kStoreVersion = 1`)**:
  - `inst_mode` occupies 1 byte from the pre-existing `reserved[5]` padding (`reserved[4]` remaining), retaining backward binary compatibility (`80 B` total `AppState`).

---

## 6. Verified Measurement Summary

### A. Polyphonic Guitar Chord Clarity (`v0.6.0 / early v0.7 N=2048` vs `Final v0.7.0 N=4096`)

| Test (`-1` semitone drop) | Early `N=2048` GUITAR | Final `N=4096` GUITAR | Improvement |
| --- | --- | --- | --- |
| **Power Chord (`E2+B2+E3+B3`) Low-Band SNR** | `-0.02 dB` | **`+21.12 dB`** | **`+21.14 dB`** |
| **Open Em 6-String Chord Low-Band SNR** | `-0.28 dB` | **`+19.27 dB`** | **`+19.55 dB`** |
| **A Major Tight-3rd Chord Low-Band SNR** | `-2.17 dB` | **`+10.38 dB`** | **`+12.55 dB`** |
| **Recorded Guitar `OFF` Re-Shift (`70–80 Hz` mud)** | `+19.4 dB` | **`+2.8 dB`** | **`-16.6 dB` mud removed** |
| **Recorded Guitar `OFF` Re-Shift (`80–90 Hz` E2 fund.)** | `-15.1 dB` | **`-0.5 dB`** | **`+14.6 dB` restored** |
| **Live Hardware Recording (`Drop-1` vs `OFF` half-step)** | Low-end roar | **`90–100 Hz: -0.5 dB`, `130–140 Hz: +0.4 dB`** | Visually & audibly clean |

### B. BASS Mode Loopback Benchmarks (`N = 4096, H = 128, M = 512`, measured on `Resona Box`)

| Test | Reference (`N=2048`) | `v0.7.0 BASS` | Result |
| --- | --- | --- | --- |
| **ASR Score (`-1` st)** `[Realistic Guitar Mode]` | `-68.15 dB` | **`-66.41 dB`** | Clean sweep, zero `0.4–1.2 kHz` step |
| **ASR Score (`-3` st)** `[Realistic Guitar Mode]` | `-50.84 dB` | **`-62.44 dB`** | **`+11.6 dB` cleaner** |
| **ASR Score (`-5` st)** `[Realistic Guitar Mode]` | `-34.81 dB` | **`-61.32 dB`** | **`+26.5 dB` cleaner** |
| **Measured RTL (`-1` / `-3` / `-5` st)** | `15.75 / 14.15 / 16.15 ms` | **`14.90 / 16.44 / 16.81 ms`** | Target latency maintained |

### C. Device CPU & Stability (`unit: 3160046836`, `firmware: 1.04`, `period = 5333 ticks`, `budget = 4266 ticks`)

- **Final Box App + DSP (`entry: 97`, `GUITAR` mode active)**: `faults = 0`, `tripped = false`, `last_ticks = 3767` (`70.6%` period), `peak_ticks = 3864` (`72.5%` period), `dsp_average_ticks = 3903`, `audio_deadline_exceeded = false`, `stable = true`.
- **Host Benchmark (`test_drop_v07.exe`)**: Guitar `18.07 us/block`, Bass `17.94 us/block` (0.99x ratio; faster than prior `19.82 us/block` Bass); all DSP pitch/latency/switch-safety & App state-machine tests passed.
- **Resona Lab Verification (`resona-lab check`)**: Gate 1 & Gate 2 all 28 checks passed.
