# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++ that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP algorithm.** Callback-pipelined 24 kHz asymmetric STFT pitch shifter (`N=1024, M=192, H=64`), 31-tap Half-Band FIR, 35 Hz HPF, SIPL phase locking, 4-pt Hann-Sinc LUT scatter, smoothed `CLARITY`, and onset-gated `ATTACK`. |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums, `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI entrypoint (`org.itg.drop-dsp`, version `0.5.0`). |
| `resona.project.json` | Name, id, version (`0.5.0`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.5.0.pdf` | Full mathematical and architectural specification of the v0.5.0 pitch-shift engine. |

## Build & Verification Rules

- **No heap allocation (`malloc`/`new`/`std::vector`)** and **no standard C math/IO library** inside device DSP code (`<resona/math.h>` only; zero trig/div inside `process()`).
- Total `State` must stay within the **64 KB (`65,536 B`)** fast SRAM module limit (`58,312 B` in `0.5.0`).
- Verification commands:
  ```powershell
  resona-lab build .
  resona-lab check .
  resona-lab pack build .
  ```
- Additional developer docs live in `docs/resona/packs.md` and `AGENTS.md`.
