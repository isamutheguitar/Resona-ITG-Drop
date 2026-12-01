# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++17 (`-std=c++17 -fno-exceptions -fno-rtti`) that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.  
Built against **Resona SDK 1.0.0** (GNU GPL v3.0).

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP engine (v0.7.0).** C++17-templated 48 kHz 2-stage `N=4096, H=128, M=512` STFT pitch shifter with block-entry dispatch (`template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>`) for `GUITAR` (Tukey-Hann `r=3072`, 45 Hz HPF, `9.00 kHz` BW, `k >= 52` shallow-valley merge, 64 peaks) and `BASS` (Hann `r=3840`, 22 Hz HPF, `7.97 kHz` BW, `k >= 30` shallow-valley merge, 48 peaks), using fused Radix-`4+4` + Radix-`(4,4,8,4,4)` FFT, fused unpack/magnitude scan, `roi_s >= p - 3` low-skirt cap, and `[p-1..p+1]` phase propagation. |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums (`P_BYPASS` .. `P_MODE`, `MODE_GUITAR`/`MODE_BASS`), `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen (5 tiles: `BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`) and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI 2 entrypoint (`org.itg.drop-dsp`, version `0.7.0`). |
| `resona.project.json` | Name, id, version (`0.7.0`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.7.0.md` | Full v0.7.0 mathematical/architectural specification, memory breakdown, and measured device/ASR benchmarks. |

## Build & Verification Rules

- **C++17 & Zero Heap Allocation**: Target compiles with `-std=c++17 -fno-exceptions -fno-rtti`. No `malloc`/`new`/`std::vector` or standard C `<cmath>`/`<cstdio>` in device DSP code (`<resona/math.h>` only; zero trig/div inside per-sample `process()`).
- **Avoid `memset` inside audio callbacks**: Resona SDK's `device/runtime.c` implements `memset()` as an unoptimized (`no-tree-loop-distribute-patterns`) 1-byte-per-cycle loop. Clearing ~60 KB in `set_param()` will stall past the 5333-tick period. Mode switches call `reset_for_mode_switch()` (clearing only the 4 KB `ola_ring` via `zero_floats()`, resetting counters, and enabling `mode_warmup = 2`).
- **Static State & Device Memory**:
  - `state_size`: `129,088 B` (pack meta) / `129,096 B` (desktop check) — `+34,312 B` vs `0.6.0` (`94,776 B`) for shared `N=4096` spectral/workspace arrays and precomputed Guitar/Bass windows (`wa_guitar[4096]`, `wa_bass[4096]`, shared `bitrev_4096[2048]`, `twid_cos[4096]`, with 12 kHz `lo_guide` removed); `fast_bytes: 157,568 B` on device (leaving `245,348 B` fast SRAM free).
  - RPK size: `20,700 B` (`code_bytes: 20,224 B` / `20,100 B` in pack meta, `psram_bytes: 29,528 B`).
- **Verification commands**:
  ```powershell
  resona-lab check .
  resona-lab pack build .
  resona-lab ui-preview . --out images/screen.png
  ```
- Additional SDK documentation lives in `docs/resona/packs.md` and `AGENTS.md`.
