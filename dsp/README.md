# ITG DROP DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**Sound Module ID:** `org.itg.drop-dsp`  
**Version:** `0.6.0` (Resona Platform ABI 2, 48 kHz Native)  

![ITG DROP DSP screen](images/screen.png)

A high-headroom 48 kHz native hybrid MR-STFT polyphonic drop-tuning DSP engine for the LIVTRA Resona Box, engineered to down-tune chords and single-note riffs cleanly from `-1` to `-7` semitones, `-1 OCT` (`-12 st`), or `O+D` (Octave + Dry) with full `~15.94 kHz` analysis bandwidth (`129x8` Blackman-Sinc), `+20.8 dB` higher low-end SFDR (`49.0 dB` on `E2 82.4 Hz`, `53.4 dB` on `A4 440 Hz`, `59.7 dB` at `14 kHz`), `11.98 ms` (`575` samples) nominal DSP delay, full `< 128 KB` DTCM fast-SRAM residency (`94,776 B`), and a load-balanced 2-stage callback pipeline (`~40%` DSP avg / `51.7%` DSP peak, zero deadline misses).

## Companion Box App

- **ITG DROP** `0.6.0` (`org.itg.drop-box`) — Recommended dedicated Box App with ITG boot splash, 9-segment instrument arc gauge, dual rotary rings (`CLARITY` & `ATTACK`), `LATCH` / `MOMENT` footswitch control, crimson RGB LED feedback, and external MIDI automation.

## Encoder controls (standalone module UI)

When opened directly inside a factory chain or standalone sound module slot (`BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`):

| Mode | Turn upper | Press upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- |
| **MODULE** | Select tile (`BYPASS` .. `ATTACK`) | Toggle edit focus | Adjust selected parameter | Toggle `ACTIVE ↔ BYPASS` | Reset selected parameter to default |

## Parameters

| Index | Name | Range | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0` | `BYPASS` | `0..1` (`ACTIVE` / `BYPASS`) | `0` (`ACTIVE`) | Zero-latency dry bypass with 3 ms clickless crossfade |
| `1` | `DROP STEP` | `0..8` (`-1` .. `-7`, `OCT`, `O+D`) | `2` (`-3`) | Polyphonic down-shift step (`-1` to `-7` st, `-12 st`, or `-12 st + Dry`) |
| `2` | `CLARITY` | `0 – 100 %` (step `5%`) | `65 %` | 32-band Bark-scaled continuous formant envelope compensation (`~70 Hz – 15.5 kHz`) |
| `3` | `ATTACK` | `0 – 100 %` (step `5%`) | `80 %` | Envelope-gated HF spectral-flux onset sync & transient preservation |

## Architecture Highlights (v0.6.0)

1. **48 kHz Native Hybrid MR-STFT (`N = 2048, M = 512, H = 128`, 2-Stage DTCM Pipelined)**
   - Runs directly at `48 kHz` without half-band decimation (`kSpecMax = 680`, `~15.94 kHz` analysis bandwidth) after a 35 Hz 2nd-order Butterworth subsonic HPF.
   - Radix-`4^5` (`1024`-pt complex -> `2048`-pt real FFT, `Δf = 23.44 Hz`) with an asymmetric analysis window centered at `nc = 2048 - 256`, exact `4.0x` COLA-normalized `M = 512` (`10.67 ms`) Hann synthesis window, and `kH = 128` (`2.67 ms`) hop load-balanced evenly across consecutive 64-frame audio callbacks (`Stage 0`: Analysis FFT + Peaks + Phase Lock + `[p-2..p+2]` propagation; `Stage 1`: Low-Band MR step + `129x8` Sinc Scatter + Clarity + Inv-FFT + OLA).
   - Entire DSP state (`94,776 B`) and `SincBin` + `129 x 8` LUT fit inside the Resona Box 128 KB DTCM fast SRAM (`~31–41%` CPU headroom remaining on device).
   - Parallel **12 kHz MR Low-Band Guide (`N_lo = 1024`, `Δf = 11.72 Hz`, 4-phase distributed)** refines sub-bin pitch and guards tightly packed bass chords (`< 984 Hz`).
2. **Same-Bin Phase Derivative & 8-Point Blackman-Windowed Sinc Kernel**
   - Tracks spectral partials down to `-54 dB` (`max 96 peaks`) using same-bin phase derivatives (`cur[p] - prev[p]`) and per-bin `[p-2..p+2]` neighborhood phase propagation (`-94 dB` bin gate) to eliminate bin-boundary striping.
   - Scatters partials via a contiguous `129 x 8` Blackman-windowed Sinc LUT (`<= -70 dB` sidelobes).
3. **Guitar-Focused Enhancements**
   - **`CLARITY` (`0–100%`)**: 32-band Bark-scaled spectral envelope equalization smoothed across time (`14%` IIR) and interpolated per bin cleanly with zero stair-stepping.
   - **`ATTACK` (`0–100%`)**: Spectral-flux transient gate (`~5.3 ms` hold, `~48 ms` cooldown) synchronizes high-frequency phase (`>= 750 Hz`) and blends HF attack partials coherently.
   - **`O+D` (Octave + Dry)**: Blends `-1 OCT` (`-12 st`, `0.68x`) with `575`-sample latency-aligned dry audio (`0.58x`).

> Full v0.6.0 algorithm specification & v0.5.0 comparison: [`ITG_DROP_Algorithm_Specification_v0.6.0.pdf`](ITG_DROP_Algorithm_Specification_v0.6.0.pdf)

## Building, Checking & Deploying

```powershell
resona-lab build .
resona-lab check .
resona-lab pack build .
```

To deploy the built `.rpk` sound module (`build/org-itg-drop-dsp.rpk`) to a connected Resona Box preset slot (e.g. Slot 45 while in safe mode):

```powershell
resona-lab app reboot --safe
resona-lab presets import --request '{\"preset\":45,\"path\":\"build\\\\org-itg-drop-dsp.rpk\",\"run\":false}'
```
