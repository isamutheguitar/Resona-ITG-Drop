# ITG DROP Algorithm Specification v0.8.0

- **Project**: `ITG DROP DSP` (`org.itg.drop-dsp`) & `ITG DROP` Box App (`org.itg.drop-box`)
- **Version**: `0.8.0`
- **Target Platform**: LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`, `48 kHz` / `64 frames` per block, `period = 5333 ticks`, Resona SDK 1.0.0, `-std=c++17 -fno-exceptions -fno-rtti`)
- **License**: GNU General Public License v3.0 (GPL-3.0)

> **v0.8.0 One-Line Summary**: Replaced Bass mode with a full-band 48 kHz pitch-synchronized WSOLA engine with integer/fractional lag separation and flat low-end response, eliminating upper dissonant ghost tones and extended-runtime high-frequency crackle while cutting Bass CPU load to ~4.8%.

---

## 1. Overview & Motivation (`v0.7.1` → `v0.8.0`)

While `v0.7.1` delivered crisp transients and clean polyphonic chords in `GUITAR` mode via Hybrid Dual-Band MR-STFT (`LF < 375 Hz @ 24 kHz` + `HF >= 375 Hz @ 48 kHz`), real-bass hardware comparison revealed three issues in `BASS` mode (`MODE_BASS`) that are completely resolved in `v0.8.0`:

1. **Dissonant Upper Ghost Overtones & Weak Low-End Punch (in `v0.7.1` Bass MR-STFT)**:
   - Using `24 kHz` LF STFT (`N = 2048, M = 256` with a short `128`-sample right tail) and peak-locked phase rotation on sustained bass fundamentals (`E1 = 41.20 Hz`, `B0 = 30.87 Hz`) introduced non-harmonic upper ghost components and thinned out fundamental low-end weight compared to time-domain bass pitch shifters.
2. **Extended-Runtime High-Frequency Crackle (`> 5.8` min / `2^24` samples)**:
   - After continuous runtime past `2^24` samples (`bass.wr` advancing beyond `16,777,216` samples), storing or differencing an unbounded continuous `float32` read pointer caused 24-bit mantissa ULP quantization steps (`0.5–1.0` sample), generating audible `5–12 kHz` crackle ("チリチリ") during cubic interpolation.
3. **`v0.8.0` Solution — Dedicated `BASS` 48 kHz Pitch-Synchronized WSOLA + Untouched `GUITAR` Dual-Band MR-STFT**:
   - `GUITAR` mode keeps the exact `v0.7.1` Dual-Band MR-STFT (`process_mode<false>()`, `597`-sample / `12.44 ms` aligned delay, `-59.4 to -65.4 dB` hardware ASR).
   - `BASS` mode switches cleanly in `DropDsp::process()` to `process_bass_wsola()`, a pure full-band `48 kHz` pitch-synchronized WSOLA engine with integer/fractional lag separation (`d_int` + `d_frac`), `8x` decimated (`6 kHz`) + `48 kHz` fine correlation search, `16 ms` (`768`-sample) Hann splice crossfade, `ATTACK`-gated transient splice hold, flat low-end response (no artificial low-shelf boost), and optional `2.2 kHz` `CLARITY` presence high-shelf.

---

## 2. Mode-Specific DSP Architecture (`v0.8.0`)

### A. `BASS` Mode (`MODE_BASS`, `process_bass_wsola`)

| Stage / Parameter | Specification (`48 kHz` Native) | Implementation Detail |
| --- | --- | --- |
| **Input Subsonic HPF** | `15 Hz` 2nd-order Butterworth HPF (`bass_hpf_15`) | Preserves `B0` (`30.87 Hz`) / `E1` (`41.20 Hz`) fundamentals cleanly while rejecting sub-10 Hz DC/rumble |
| **Delay Ring & Interpolation** | `4096`-sample ring (`kBassBufSize`), 4-pt Cubic Hermite (`read_cubic_lag`) | Splits `cur_lag` into `uint32_t d_int` and `float d_frac`, eliminating `float32` mantissa ULP quantization after `2^24` samples |
| **Pitch-Sync Period Search (`bass_find_best_jump`)** | Stage 1: `8x` decimated (`6 kHz`, `550 Hz` LP pre-filter, `64`-sample LP template = `10.67 ms`)<br>Stage 2: `48 kHz` `±6`-sample fine correlation (`64`-sample window) | Signed-square normalized correlation (division without `sqrtf`), searches `[200 .. cur_lag - 96]` @ `48 kHz` with `+2.5%` larger-period bias to avoid octave-up false locks & minimize splice rate; deterministic bypass on silence (`t_en < 1e-8`) |
| **Splice Window & Trigger** | `768`-sample (`16.0 ms`) raised-cosine Hann crossfade (`bass_fade_lut`) | Triggers at `lag >= 1850` (forced by `lag >= 2200`); **`ATTACK`** (`attack_pct > 10%`) defers splices across rising note onsets (`env_fast > env_slow * 1.55 && env_fast > 0.02`) |
| **Tone (`CLARITY` & Low End)** | `2.2 kHz` `Q = 0.707` high-shelf biquad (`bass_pres_coeff`) | Flat `0 dB` at default `CLARITY = 65%` (`-3.5 dB .. +2.5 dB` range); **no low-shelf boost** so the natural bass weight stays punchy and un-boomy |
| **`O+D` Dry Compensation** | `dry_comp_delay = 768` samples (`16.0 ms`), `0.58 * dry + 0.68 * wet` | Aligns dry direct signal cleanly with WSOLA operating lag |
| **Low-Frequency Power Savings** | Eliminates `IsBass = true` MR-STFT instantiation | Shrinks DSP `.rpk` (`50,640 B → 38,196 B`) and cuts live Bass CPU dramatically (`~4.8%` avg) |

### B. `GUITAR` Mode (`MODE_GUITAR`, `process_mode<false>`)

Retains the proven `v0.7.1` Hybrid Dual-Band MR-STFT unchanged:
- **LF Band (`< 375 Hz`, `24 kHz` via 23-tap Blackman-Harris Halfband)**: `N = 2048, H = 64, M = 256` (`4.0x` COLA, `11.72 Hz/bin`), `Tukey-Hann r = 1536`, `45 Hz` HPF.
- **HF Band (`>= 375 Hz`, `48 kHz` native)**: `N = 2048, H = 128, M = 512` (`4.0x` COLA, `23.44 Hz/bin`), `Hann r = 1792`, `45 Hz` HPF, `<= 12.00 kHz` output bandwidth.
- **Sample-Aligned Latency**: Exact `597` samples (`12.44 ms @ 48 kHz`) across `LF`, `HF`, and `O+D` dry compensation (`kHbDelay48k = 22`).
- **Perceptual Controls**: Crossover-guarded 32-band Bark `CLARITY` (`b <= 4` LF, `b >= 6` HF) and HF spectral-flux onset-gated `ATTACK`.

---

## 3. Verified Measurements (`v0.8.0`)

### A. Build, Gate Checks & Host DSP Verification (`v0.8.0`)

- **`resona-lab check` (`org.itg.drop-dsp` `0.8.0`)**: **30 / 30 checks passed** (finite/bounded across silence, impulse, DC ±1, 100 Hz square, white noise, 20 Hz–20 kHz sweep, pluck phrase, deterministic reset, min/max across all 5 parameters, zero forbidden imports `130,048 B`, static `state = 123,664 B`).
- **Compiled Artifact Sizes (`v0.8.0`)**:
  - `org-itg-drop-dsp.rpk`: **`38,196 B`** (`code: 37,596 B`, `64` relocations, `state: 123,652 B` — vs `50,640 B` RPK / `50,040 B` code in `v0.7.1`)
  - `org-itg-drop-box.rpk`: **`22,892 B`** (`image: 22,704 B`, `bss: 0 B`, `15` relocations, `state: 80 B`, `heap: 32,768 B`)
- **Production Verification Harness (`verify_prod_drop.exe`, `0.8.0` source)**: **`SUMMARY: 0 failure(s)`**
  - All 9 Bass steps (`-1`..`-7`, `OCT`): finite & clean (`pk = 0.411`, `rms = 0.2138–0.2159`); `O+D` (`pk = 0.339`, `rms = 0.1483`).
  - **Bass Block-Size Invariance (`64 / 17 / 1`)**: **`max_diff = 0`** (bit-identical across arbitrary frame sizes).
  - **Guitar Mode Sanity (`DROP_M4`, `220 Hz`)**: **`rms = 0.1561`**, finite & nominal.
- **Extended-Runtime Stress Test (`verify_longrun.exe`, `> 2^24` samples = `20,600,000` samples elapsed, `-4` st on `E1 = 41.20 Hz` + harmonics)**:
  - Shifted fundamental (`32.70 Hz`): **`-26.97 dB`**
  - Non-harmonic ghost bands (`44–61 Hz`: **`-75.19 dB`**, `70–94 Hz`: **`-75.28 dB`**) — ~`48 dB` below fundamental
  - High-frequency `5–12 kHz` noise floor: **`-101.53 dB`** (`d2_rms = 0.000026`) — completely free of ULP mantissa crackle.

### B. Resona Box Hardware Telemetry (Measured on Identical Bass WSOLA Engine Before `0.8.0` Metadata Bump)

- **Platform**: `Resona Box`, `firmware: 1.04`, `ITG SUITE` (`entry: 97`), Bass WSOLA DSP (`code_bytes: 37,632 B`, `fast_bytes: 169,600 B`, `psram_bytes: 47,024 B`):
  - **`cpu_percent`**: **`4.8%`** (`peak_percent: 28.1%`)
  - **`fault`**: **`0`**, **`tripped`**: **`false`**
  - Note: Zero DSP algorithm changes occurred between this hardware measurement and the `0.8.0` version bump.
