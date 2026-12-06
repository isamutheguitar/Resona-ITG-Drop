# ITG DROP Algorithm Specification v0.8.2

- **Project**: `ITG DROP DSP` (`org.itg.drop-dsp`) & `ITG DROP` Box App (`org.itg.drop-box`)
- **Version**: `0.8.2`
- **Target Platform**: LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`, `48 kHz` / `64 frames` per block, `period = 5333 ticks`, Resona SDK 1.0.0, `-std=c++17 -fno-exceptions -fno-rtti`)
- **License**: GNU General Public License v3.0 (GPL-3.0)

> **v0.8.2 One-Line Summary**: Fixes `v0.8.1` Bass-mode single-block RISC-V CPU overrun (`faults: 1` silence) by making WSOLA correlation division-free with stride-2 `48`-tap LP + stride-4 verification and `cooldown = 96/128` (`<= 1` probe per `64`-frame block), keeping `~5.8 ms` impulse / `~14–17 ms` playing RTL and ghost-free low end at **`4.5%` avg / `14.9%` peak** device CPU.

---

## 1. Root-Cause Fix (`v0.8.1` → `v0.8.2`)

On real hardware in `MODE_BASS`, `v0.8.1` triggered an audio engine fault (`faults: 1`, `active: false`, `last_ticks: 4989 / 5333 = 93.5%+`) right after picking a bass note (`lag >= 384`):
- `cooldown = 16u` with `(wr & 7u) == 0u` allowed `bass_find_best_jump()` to execute up to **3 times inside a single 64-frame audio block** (`1.33 ms`) whenever `corr_ok == false` before `1 * T` entered the search window.
- Combined with `kWinLp = 96` full-rate taps (`+50%`), a `384`-tap `48 kHz` verification loop, and `~200` `fdiv.s` divisions per search, peak block execution exceeded `5333` ticks and tripped firmware audio fault protection to silence.

### `v0.8.2` Real-Time CPU Optimization (Exact Same Latency & Quality)

| Optimization in `DropDsp::bass_find_best_jump` & Loop | Before (`v0.8.1`) | After (`v0.8.2`) |
| --- | --- | --- |
| **Per-Block Probe Rate Limit (`cooldown`)** | `16` (`0.33 ms`, up to `3` calls / `64`-frame block) | **`96` on miss / `128` post-splice** (`2.0–2.67 ms`, strictly `<= 1` call / block) |
| **Division-Free Cross-Multiply Scoring** | `dot * dot / c_en` (`~200 fdiv.s` / search) | **`d2 * best_den > best_num * c_en`** (`0` divisions in search loop!) |
| **Coarse `16 ms` Search (`lp_ring`)** | `96` taps × every `j_lp` (`1` stride) | **Stride-2 `48` taps** (`550 Hz` LP stream @ `3 kHz` effective) × **stride-2 `j_lp` + `±1` neighbor** (`~4x` fewer MACs) |
| **Fine Alignment & `8 ms` Verify (`ring`)** | `64` taps × `17` offsets + `384` verify taps | **Stride-2 `32` taps** × `17` offsets + **stride-4 `96` verify taps** |

---

## 2. Verified Measurements (`v0.8.2`)

### A. Resona Box Live Hardware Telemetry (`unit: 3160046836`, `firmware: 1.04`, `BASS` Mode Active)

- **`org.itg.drop-dsp` `0.8.2` (`entry: 103`, inside `ITG DROP 0.8.2`)**:
  - **`active: true`**, **`enabled: true`**, **`faults: 0`**, **`tripped: false`**
  - **`last_ticks: 240` (`cpu_percent: 4.5%`)**, **`peak_ticks: 792` (`peak_percent: 14.9%`)** (down from `93.5%+` fault in `v0.8.1` and `28.1%` peak in `v0.8.0`!)
  - Memory: `code_bytes: 39,040 B`, `fast_bytes: 169,472 B`, `psram_bytes: 48,412 B` (`.rpk: 39,584 B`, `state: 122,124 B` / `check: 122,136 B`).

### B. Host Latency, Audio Quality & Stress Verification (`v0.8.2`)

- **`resona-lab check` (`org.itg.drop-dsp` `0.8.2`)**: All checks passed (`no forbidden imports: 131,072 B`, `state: 122,136 B`).
- **Production Unit Tests (`verify_prod_drop.exe`)**: **`SUMMARY: 0 failure(s)`** — all 9 Bass steps finite, Bass block-size invariance (`64/17/1`): **`max_diff = 0`**, Guitar mode sanity (`rms = 0.1561`).
- **Impulse Onset Latency (`verify_v081_latency.exe`)**:
  - `-1 Bass`: **`136` samples (`2.83 ms` DSP / `~5.81 ms` est. HW RTL)**, `pk = +0.735`
  - `-4 Bass`: **`161` samples (`3.35 ms` DSP / `~6.33 ms` est. HW RTL)**, `pk = +0.899`
  - `OCT Bass`: **`256` samples (`5.33 ms` DSP / `~8.31 ms` est. HW RTL)**, `pk = +0.999`
- **Real Bass Riff Simulation (`Direct Bass 48 kHz`)**:
  - `-1 st`: **`avg = 11.64 ms` DSP** (`p50 = 11.52 ms` → `~14.6 ms` est. HW RTL)
  - `-4 st`: **`avg = 14.09 ms` DSP** (`p50 = 13.78 ms` → `~17.1 ms` est. HW RTL); `E1 h1 (32.7 Hz) = -23.90 dB`, ghost bands `45–58 Hz = -53.22 dB`, `73–90 Hz = -52.04 dB`.
- **Extended-Runtime Stress Test (`verify_longrun.exe`, `20.6M` samples `> 2^24`)**:
  - `f0 (32.7 Hz) = -26.40 dB`, non-harmonic `44–61 Hz = -55.34 dB`, `5–12 kHz` noise floor = **`-101.45 dB`** (`d2_rms = 0.000026`).
