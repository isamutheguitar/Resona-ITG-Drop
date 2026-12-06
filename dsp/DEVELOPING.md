# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++17 (`-std=c++17 -fno-exceptions -fno-rtti`) that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.  
Built against **Resona SDK 1.0.0** (GNU GPL v3.0).

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP engine (v0.8.0).** Dual-engine C++17 drop shifter:<br>• **Guitar (`process_mode<false>`)**: Hybrid dual-band MR-STFT sharing an `N = 2048` Radix-`(4,4,4,4,4)` FFT core — **LF Band** (`< 375 Hz`, `24 kHz` via 23-tap Blackman-Harris halfband FIR, `H=64, M=256`, `Tukey r=1536`, `45 Hz` HPF) + **HF Band** (`>= 375 Hz`, `48 kHz` native, `H=128, M=512`, `Hann r=1792`, `<= 12.00 kHz`), aligned via `kHbDelay48k = 22` (`597 samples = 12.44 ms @ 48 kHz`).<br>• **Bass (`process_bass_wsola`)**: Full-band `48 kHz` pitch-synchronized WSOLA (`15 Hz` 2nd-order Butterworth HPF, `4096`-sample ring with integer/fractional lag separation for ULP-free Cubic Hermite interpolation past `2^24` samples, `8x` decimated `6 kHz` correlation + `48 kHz ±6`-sample fine alignment in `bass_find_best_jump`, `768`-sample / `16 ms` Hann crossfade, `ATTACK` transient splice hold, `2.2 kHz` `CLARITY` presence shelf flat at `65%`, zero low-shelf boost). |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums (`P_BYPASS` .. `P_MODE`, `MODE_GUITAR`/`MODE_BASS`), `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen (5 tiles: `BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`) and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI 2 entrypoint (`org.itg.drop-dsp`, version `0.8.0`). |
| `resona.project.json` | Name, id, version (`0.8.0`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.8.0.md` | v0.8.0 Bass WSOLA + Guitar MR-STFT specification, ULP crackle fix, memory/CPU telemetry, and verified benchmarks. |

## Build & Verification Rules

- **C++17 & Zero Heap Allocation**: Target compiles with `-std=c++17 -fno-exceptions -fno-rtti`. No `malloc`/`new`/`std::vector` or standard C `<cmath>`/`<cstdio>` in device DSP code (`<resona/math.h>` only; zero trig/div inside per-sample `process()` except single correlation division inside `bass_find_best_jump`).
- **Integer/Fractional Lag Separation in WSOLA**: Never store an unbounded cumulative read index in `float32` — past `2^24` samples (`~5.8` min @ `48 kHz`), `float32` 24-bit mantissa ULP rounds read positions by `0.5–1.0` sample. Keep integer delay (`d_int`) and fractional residual (`d_frac`) separated from `uint32_t bass.wr`.
- **Avoid `memset` inside audio callbacks**: Resona SDK's `device/runtime.c` implements `memset()` as an unoptimized (`no-tree-loop-distribute-patterns`) 1-byte-per-cycle loop. Mode switches call `reset_for_mode_switch()` using `zero_floats()` cleanly.
- **Static State & Device Memory (v0.8.0)**:
  - `state_size`: `123,652 B` (pack meta) / `123,664 B` (`resona-lab check`).
  - RPK size: `38,196 B` (`code_bytes: 37,596 B`, `64` relocations; shrinking `-12.4 KB` vs `v0.7.1` by dropping `IsBass = true` MR-STFT instantiation).
- **Block-Size Invariance**: Both `process_mode<false>` and `process_bass_wsola` produce bit-identical (`max_diff = 0`) output across arbitrary `frames` (`64`, `17`, `1`).
- **Verification commands**:
  ```powershell
  resona-lab check .
  resona-lab pack build .
  resona-lab ui-preview . --out images/screen.png
  ```
- Additional SDK documentation lives in `docs/resona/packs.md` and `AGENTS.md`.
