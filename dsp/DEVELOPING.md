# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++ that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP algorithm.** Callback-pipelined 24 kHz asymmetric STFT pitch shifter (`N=1024, M=512, H=64`), 63-tap Kaiser (`beta=7.5`) Half-Band FIR, 35 Hz HPF, SIPL phase locking, 8-pt Kaiser-Sinc (`beta=6.5`) LUT scatter, smoothed `CLARITY`, and onset-gated `ATTACK`. |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums, `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI entrypoint (`org.itg.drop-dsp`, version `0.6.0`). |
| `resona.project.json` | Name, id, version (`0.6.0`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.6.0.pdf` | Full mathematical and architectural specification and `v0.5.0` -> `v0.6.0` comparison. |

## Build & Verification Rules

- **No heap allocation (`malloc`/`new`/`std::vector`)** and **no standard C math/IO library** inside device DSP code (`<resona/math.h>` only; zero trig/div inside `process()`).
- Total `State` stays in fast DTCM/SRAM (`94,768 B` packed state in `0.6.0`).
- Verification commands:
  ```powershell
  resona-lab build .
  resona-lab check .
  resona-lab pack build .
  ```
- Additional developer docs live in `docs/resona/packs.md` and `AGENTS.md`.
