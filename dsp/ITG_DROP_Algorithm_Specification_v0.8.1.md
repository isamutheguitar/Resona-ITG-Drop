# ITG DROP Algorithm Specification v0.8.1

- **Project**: `ITG DROP DSP` (`org.itg.drop-dsp`) & `ITG DROP` Box App (`org.itg.drop-box`)
- **Version**: `0.8.1`
- **Target Platform**: LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`, `48 kHz` / `64 frames` per block, `period = 5333 ticks`, Resona SDK 1.0.0, `-std=c++17 -fno-exceptions -fno-rtti`)
- **License**: GNU General Public License v3.0 (GPL-3.0)

> **v0.8.1 One-Line Summary**: Eliminates Bass-mode WSOLA latency drift (`42.23 ms → ~5.8 ms` impulse / `~14–17 ms` playing RTL) via `128`-sample silence/attack hold, fixed `env_slow` sustain-envelope tracking, unbiased earliest-`1*T` correlation-gated splicing (`0.93` LP / `0.90` fine), and an `8 ms` (`384`-sample) Hann crossfade, while keeping `v0.8.0`'s clean `E1`/`B0` low end and crackle-free long-runtime stability.

---

## 1. Root-Cause Diagnosis (`v0.8.0` → `v0.8.1`)

Hardware Analyzer testing on `ITG_DROP_v0.8.0 / -1(Bass)` showed **`RTL = 42.23 ms (2,027 samples)`** despite great tone. Analysis of `process_bass_wsola()` identified four compounding causes:

1. **`want_splice = 1850.0f` + Unbounded Idle Drift (`~38.5–46 ms`)**:
   - In `v0.8.0`, `bass.lag` continued incrementing even during silence until `1850–2200` samples (`38.5–45.8 ms`) before triggering a jump, leaving idle latency floating near `1,884` samples (`+ 143` HW = `2,027` samples = `42.23 ms`) when an impulse or riff onset arrived.
2. **Symmetric vs Asymmetric Transient Envelope Bug (`transient_rising` stuck `true`)**:
   - `bass.env_fast` (`0.015` attack / `0.0008` decay) tracks waveform peaks (`~1.0 * A`), while `bass.env_slow` (`0.0005` symmetric) tracks `E[|x|]` (`~0.63 * A`). Because `1.0 / 0.63 > 1.55`, `bass.env_fast > bass.env_slow * 1.55f` remained permanently `true` on sustained bass harmonics, overriding `1850` and forcing every splice all the way to **`2200` samples (`45.8 ms` + fade overshoot = `49 ms`)**.
3. **Larger-Period Bias (`+2.5%`) Delaying Low-Latency Resets**:
   - Biasing `bass_find_best_jump` toward larger jumps skipped `1 * T` on `A` / `D` / `G` notes whenever multiple periods fit, keeping average operating lag needlessly high (`34.1 ms` DSP on real bass riffs).
4. **`16 ms` (`768`-sample) Crossfade Overhang & `O+D` Dry Offset (`768`)**:
   - Shortening `kBassFadeLen` to **`384` samples (`8.0 ms`)** and aligning `O+D` dry delay to **`597` samples (`12.44 ms`, matching Guitar mode)** tightens latency overshoot during splices and synchronizes Octave+Dry attacks.

---

## 2. `v0.8.1` Low-Latency WSOLA Changes (`MODE_BASS`)

| Stage / Parameter | `v0.8.0` | `v0.8.1` | Effect |
| --- | --- | --- | --- |
| **Idle / Attack Lag Hold (`kBassIdleLag`)** | Unbounded (`96..2200` cycling) | **`128.0` samples (`2.67 ms`)**, held steady after `2400` silent samples via smooth `384`-sample crossfade return after `1440` silent samples | Every note onset & Analyzer impulse starts at **`~2.8–5.3 ms` DSP (`~5.8–8.3 ms` est. HW RTL)** |
| **Transient Envelope (`env_slow`)** | `(ax - env_slow) * 0.0005f` (always `< env_fast / 1.55`) | **`(bass.env_fast - bass.env_slow) * 0.0004f`** (`env_fast / env_slow → 1.0` in sustain; triggers at `1.45x` on true pick onsets) | Unlocks normal splicing after `~40–60 ms` pick attack |
| **Earliest-`1*T` Search & Dual-Stage Gate** | Unconditional trigger at `>= 1850` with `+2.5%` larger-period bias | Probes starting at `lag >= 384` every `8` samples (`cooldown = 16`): **`16 ms` LP `96`-sample window `>= 0.93` (`0.8649` sq) + `48 kHz` `±8`-sample fine align & `384`-sample verify `>= 0.90` (`0.81` sq)**, force cap `1600`; **zero period-multiple bias** | High/mid bass notes (`>= 73 Hz`) reset immediately to `~24` samples at `lag <= 700`; `E1` (`41.2 Hz`) & `B0` (`30.9 Hz`) reject half-period (`T/2`) locks (`lpc < 0.93`) and reset straight back to `~24` samples at `1 * T` (`avg ~ 11.6–14.0 ms` DSP on real bass!) |
| **Splice Crossfade (`kBassFadeLen`)** | `768` samples (`16.0 ms`) | **`384` samples (`8.0 ms`)** | Halves splice latency overshoot |
| **`O+D` Dry Alignment (`dry_comp_delay`)** | `768` samples | **`597` samples (`12.44 ms`)** | Matches average Bass WSOLA operating lag & Guitar mode |

`MODE_GUITAR` (`process_mode<false>()`) remains completely unchanged (`v0.7.1` Hybrid Dual-Band MR-STFT, `597`-sample / `12.44 ms` aligned delay).

---

## 3. Verified Measurements (`v0.8.1`)

### A. Build, Gate Checks & Hardware Telemetry (`v0.8.1`)

- **`resona-lab check` (`org.itg.drop-dsp` `0.8.1`)**: All checks passed (`no forbidden imports: 130,560 B`, static `state: 122,136 B`).
- **Compiled Artifacts (`v0.8.1`)**:
  - `org-itg-drop-dsp.rpk`: **`39,224 B`** (`code: 38,624 B`, `64` relocations, `state: 122,124 B`)
  - `org-itg-drop-box.rpk`: **`22,892 B`** (`image: 22,704 B`, `bss: 0 B`, `15` relocations, `state: 80 B`, `heap: 32,768 B`)
- **Resona Box Live Device (`unit: 3160046836`, `org.itg.drop-dsp` `0.8.1`, `entry: 101`, `GUITAR` default boot)**:
  - `enabled: true`, `fault: 0`, `tripped: false`, `code_bytes: 38,656 B`, `fast_bytes: 169,088 B`, `psram_bytes: 48,052 B`, `cpu_percent: 49.5%`, `peak_percent: 51.3%`.

### B. Latency, Spectral Quality & Long-Runtime Stress Verification (`v0.8.1`)

- **Impulse Onset Latency (`verify_v081_latency.exe`, after `5s` idle silence)**:
  - **`-1 Bass`**: `dsp_delay = 136` samples (**`2.83 ms`** DSP, **`~5.81 ms`** est. HW RTL vs `42.23 ms` in `v0.8.0`, positive peak `pk = +0.735`)
  - **`-4 Bass`**: `dsp_delay = 161` samples (**`3.35 ms`** DSP, **`~6.33 ms`** est. HW RTL, `pk = +0.899`)
  - **`OCT Bass`**: `dsp_delay = 256` samples (**`5.33 ms`** DSP, **`~8.31 ms`** est. HW RTL, `pk = +0.999`)
- **Real Bass Riff Simulation (`Direct Bass` `48 kHz`)**:
  - **`-1 st`**: **`avg = 11.62 ms` (`558` samples)** DSP (`p50 = 11.50 ms` -> **`~14.6 ms` est. HW RTL**)
  - **`-4 st`**: **`avg = 14.03 ms` (`673` samples)** DSP (`p50 = 13.72 ms` -> **`~17.0 ms` est. HW RTL**); `E1 h1(32.7 Hz) = -23.91 dB` (matches `v0.8.0` `-23.83 dB`), ghost bands `45–58 Hz = -52.17 dB`, `73–90 Hz = -50.31 dB`.
- **Production Unit Tests (`verify_prod_drop.exe`)**: **`SUMMARY: 0 failure(s)`** — all 9 Bass steps finite (`pk = 0.411..0.494`, `O+D rms = 0.2003`), Bass block-size invariance (`64/17/1`): **`max_diff = 0`**, Guitar mode sanity: `rms = 0.1561`.
- **Extended-Runtime Stress Test (`verify_longrun.exe`, `20,600,000` samples `> 2^24` elapsed, `-4 st` on `41.20 Hz` `E1`)**:
  - `f0 (32.7 Hz) = -26.68 dB`, non-harmonic `44–61 Hz = -52.56 dB`, `5–12 kHz` noise floor = **`-101.53 dB`** (`d2_rms = 0.000026`).
