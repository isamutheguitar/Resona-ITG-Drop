# ITG DROP (`v0.6.0`)

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG DROP Cover" width="220" />
  <img src="box/images/screen.png" alt="ITG DROP Box App" width="409" />
</p>

Polyphonic drop-tuning pitch shifter Sound Module (`dsp/`) and dedicated pedal Box App (`box/`) for the **LIVTRA Resona Box** (`riscv-none-elf`, 48 kHz / 64-frame blocks).

## Release `v0.6.0` Highlights

- **DSP Engine (`dsp/`, `org.itg.drop-dsp` `0.6.0`)**:
  - Callback-pipelined 24 kHz asymmetric-window STFT pitch shifter (`N = 1024`, synthesis overlap `M = 512`, hop `H = 64`).
  - **63-tap Kaiser (`beta = 7.5`) Half-Band FIR** downsampler/upsampler and **35 Hz DC/sub-bass HPF**.
  - **SIPL** peak-locked phase propagation + **8-pt Kaiser-Sinc (`beta = 6.5`) LUT** frequency-domain scatter, plus smoothed `CLARITY` and onset-gated `ATTACK`.
  - **Measured ToneBench performance (`-1`, `-3`, `-5` st)**: RTL `16.58 ms` / `15.81 ms` / `15.96 ms`, ASR `-66.96 dB` / `-61.54 dB` / `-62.52 dB`.
- **Dedicated Box App (`box/`, `org.itg.drop-box` `0.6.0`)**:
  - Requires `org.itg.drop-dsp` `0.6.0`, with dedicated UI, encoder controls (`SELECTOR` / `ENC2`), `LATCH`/`MOMENT` bypass, ITG boot splash (`itg_splash.h`), and MIDI CC `#80` / `#81`.
- **Algorithm Specification**:
  - [ITG_DROP_Algorithm_Specification_v0.6.0.pdf](dsp/ITG_DROP_Algorithm_Specification_v0.6.0.pdf) (architecture, mathematical derivation, and `v0.5.0` -> `v0.6.0` comparison).

## Repository Layout

| Path | Description | Version |
| --- | --- | --- |
| [`dsp/`](dsp/) | Sound Module (`org.itg.drop-dsp`) C++ source, UI, pack manifest, and spec PDF | `0.6.0` |
| [`box/`](box/) | Dedicated Box App (`org.itg.drop-box`) C++ source, boot splash, and controller UI | `0.6.0` |
| [`LICENSE`](LICENSE) | GNU General Public License v3.0 (`GPL-3.0-or-later`) | — |

## Build & Verify (from source)

Requires **LIVTRA Creator Lab** (`resona-lab`):

```powershell
# Verify & build Sound Module RPK
cd dsp
resona-lab check .
resona-lab pack build .

# Build Box App RPK
cd ..\box
resona-lab app build .
```

## License

Licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`). See [`LICENSE`](LICENSE).
