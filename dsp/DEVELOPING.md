# ITG DROP DSP — Developer Notes

A Resona Sound Module written in C++17 (`-std=c++17 -fno-exceptions -fno-rtti`) that runs on the LIVTRA Resona Box (`riscv-none-elf`, `rv32imafdc`) and on desktop via Resona Lab.  
Built against **Resona SDK 1.0.0** (GNU GPL v3.0).

| File | What it is |
| --- | --- |
| `src/DropDsp.hpp`, `src/DropDsp.cpp` | **Core DSP engine (v0.8.2).** Dual-engine C++17 drop shifter:<br>• **Guitar (`process_mode<false>`)**: Hybrid dual-band MR-STFT sharing an `N = 2048` Radix-`(4,4,4,4,4)` FFT core (`597 samples = 12.44 ms @ 48 kHz`).<br>• **Bass (`process_bass_wsola`)**: Full-band `48 kHz` low-CPU/low-latency pitch-synchronized WSOLA (`15 Hz` HPF, `4096`-sample ring with integer/fractional lag separation, `kBassIdleLag = 128` silence/attack hold, `env_slow` tracking `env_fast`, division-free stride-2 `48`-tap `6 kHz` coarse + `32`-tap `48 kHz` fine + stride-4 `96`-tap `384`-sample verify, `cooldown = 96/128` limiting probes to `<= 1` per `64`-frame block, `384`-sample / `8 ms` Hann crossfade, `O+D` aligned to `597` samples). |
| `src/dsp.cpp`, `src/dsp.h` | **Module bridge.** Connects Resona DSP lifecycle/callbacks to `DropDsp`. |
| `src/params.h` | Parameter enums (`P_BYPASS` .. `P_MODE`, `MODE_GUITAR`/`MODE_BASS`), `kDropAlpha` pitch ratios, `kParams`, and `kParamExt` definitions. |
| `src/ui.cpp`, `src/ui.h` | Standalone 320 x 172 module screen (5 tiles: `BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`) and two-encoder navigation. |
| `src/main.cpp` | Resona module ABI 2 entrypoint (`org.itg.drop-dsp`, version `0.8.2`). |
| `resona.project.json` | Name, id, version (`0.8.2`), API level, and source file list. |
| `ITG_DROP_Algorithm_Specification_v0.8.2.md` | v0.8.2 division-free low-CPU Bass WSOLA fix specification and live device telemetry (`4.5%` avg / `14.9%` peak CPU). |

## Build & Verification Rules

- **C++17 & Zero Heap Allocation**: Target compiles with `-std=c++17 -fno-exceptions -fno-rtti`. No `malloc`/`new`/`std::vector` or standard C `<cmath>`/`<cstdio>` in device DSP code (`<resona/math.h>` only; zero `sqrtf`/`fdiv.s`/trig inside per-sample `process()` and WSOLA search loops).
- **Real-Time Budget Guard (`cooldown >= 96`)**: Never allow `bass_find_best_jump()` to trigger multiple times within a single `64`-frame audio block (`cooldown = 96u` on miss, `128u` post-splice).
- **Integer/Fractional Lag Separation in WSOLA**: Never store an unbounded cumulative read index in `float32` — past `2^24` samples (`~5.8` min @ `48 kHz`), `float32` 24-bit mantissa ULP rounds read positions by `0.5–1.0` sample. Keep integer delay (`d_int`) and fractional residual (`d_frac`) separated from `uint32_t bass.wr`.
- **Avoid `memset` inside audio callbacks**: Resona SDK's `device/runtime.c` implements `memset()` as an unoptimized (`no-tree-loop-distribute-patterns`) 1-byte-per-cycle loop. Mode switches call `reset_for_mode_switch()` using `zero_floats()` cleanly.
- **Static State & Device Memory (v0.8.2)**:
  - `state_size`: `122,124 B` (pack meta) / `122,136 B` (`resona-lab check`).
  - RPK size: `39,584 B` (`code_bytes: 38,984 B`, `64` relocations; live `BASS` mode CPU `4.5%` avg / `14.9%` peak).
- **Block-Size Invariance**: Both `process_mode<false>` and `process_bass_wsola` produce bit-identical (`max_diff = 0`) output across arbitrary `frames` (`64`, `17`, `1`).
- **Verification commands**:
  ```powershell
  resona-lab check .
  resona-lab pack build .
  resona-lab ui-preview . --out images/screen.png
  ```
- Additional SDK documentation lives in `docs/resona/packs.md` and `AGENTS.md`.
