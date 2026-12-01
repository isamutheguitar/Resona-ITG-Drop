# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++17 (`-std=c++17 -fno-exceptions -fno-rtti`) that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.  
Built against **Resona SDK 1.0.0** (GNU GPL v3.0).

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP engine (v0.7.1).** C++17 hybrid dual-band MR-STFT pitch shifter sharing a unified `N = 2048` Radix-`(4,4,4,4,4)` FFT core: **LF Band** (`< 375 Hz`, `24 kHz` via 23-tap Blackman-Harris halfband FIR, `H=64, M=256`, `11.72 Hz/bin`, Guitar `Tukey r=1536` / 45 Hz HPF, Bass `Hann r=1920` / 22 Hz HPF) + **HF Band** (`>= 375 Hz`, `48 kHz` native, `H=128, M=512`, `Hann r=1792`, `23.44 Hz/bin`, Guitar `<= 12.00 kHz`, Bass `<= 7.97 kHz`), aligned via `kHbDelay48k = 22` (`597 samples = 12.44 ms @ 48 kHz`). Features hot kernels with `optimize("O3,no-tree-loop-distribute-patterns")`, `always_inline` `bfly4`, branchless `bitrev_swaps[512]`, `kMinBin` left-wall `mag[11]` continuity fix, and crossover-safe 32-band Bark `CLARITY`. |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums (`P_BYPASS` .. `P_MODE`, `MODE_GUITAR`/`MODE_BASS`), `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen (5 tiles: `BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`) and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI 2 entrypoint (`org.itg.drop-dsp`, version `0.7.1`). |
| `resona.project.json` | Name, id, version (`0.7.1`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.7.1.md` | v0.7.1 dual-band transient-smear fix specification, memory/CPU telemetry, and measured Analyzer benchmarks. |

## Build & Verification Rules

- **C++17 & Zero Heap Allocation**: Target compiles with `-std=c++17 -fno-exceptions -fno-rtti`. No `malloc`/`new`/`std::vector` or standard C `<cmath>`/`<cstdio>` in device DSP code (`<resona/math.h>` only; zero trig/div inside per-sample `process()`).
- **Avoid `memset` inside audio callbacks**: Resona SDK's `device/runtime.c` implements `memset()` as an unoptimized (`no-tree-loop-distribute-patterns`) 1-byte-per-cycle loop. Mode switches call `reset_for_mode_switch()` using `zero_floats()` cleanly.
- **Static State & Device Memory (v0.7.1)**:
  - `state_size`: `102,044 B` (pack meta) / `102,056 B` (desktop check) — shared `N=2048` tables (`twid_cos[2048]`, `bitrev_swaps[512]`, shared `out_re/im[1024]`, separate `wa_lf_*`/`wa_hf` eliminating trig on mode switch) and compact `LfBand`/`HfBand` state (`fast_bytes: 160,384 B` on device, `4.6 KB` below v0.7.0).
  - RPK size: `50,640 B` (`code_bytes: 50,040 B` pack meta / `50,048 B` on device, 64 relocations, `psram_bytes: 59,468 B`).
- **Block-Size Invariance**: Sample-by-sample `hb_phase` interleaving guarantees bit-exact (`0.00e+00`) equivalence across arbitrary `frames` (`1`, `17`, `64`, `128`, `256`).
- **Verification commands**:
  ```powershell
  resona-lab check .
  resona-lab pack build .
  resona-lab ui-preview . --out images/screen.png
  ```
- Additional SDK documentation lives in `docs/resona/packs.md` and `AGENTS.md`.
