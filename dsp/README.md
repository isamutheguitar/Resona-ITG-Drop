# ITG DROP DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**Sound Module ID:** `org.itg.drop-dsp`  
**Version:** `0.5.0` (Resona Platform API 1, 48 kHz)  

![ITG DROP DSP screen](images/screen.png)

A low-latency polyphonic drop-tuning DSP engine for the LIVTRA Resona Box, engineered to down-tune chords and single-note riffs cleanly from `-1` to `-7` semitones, `-1 OCT` (`-12 st`), or `O+D` (Octave + Dry) with minimal latency (`9.92 ms` / `476` samples DSP, `~14.5 ms` roundtrip on hardware) and low CPU overhead (`28.2%` peak / `18.5%` average @ 64-frame blocks).

## Companion Box App

- **ITG DROP** `0.5.0` (`org.itg.drop-box`) — Recommended dedicated Box App with a 9-segment instrument arc gauge, dual rotary rings (`CLARITY` & `ATTACK`), `LATCH` / `MOMENT` footswitch control, crimson RGB LED feedback, and external MIDI automation.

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
| `2` | `CLARITY` | `0 – 100 %` (step `5%`) | `65 %` | Band-limited (`120 Hz – 6.5 kHz`) smoothed formant & presence recovery |
| `3` | `ATTACK` | `0 – 100 %` (step `5%`) | `80 %` | Envelope-gated pick transient onset sync & crisp attack preservation |

## Architecture Highlights

1. **Callback-Pipelined 24 kHz Asymmetric-Window STFT (`N = 1024, M = 192, H = 64`)**
   - Linear-phase 31-tap Kaiser Half-band 2x Decimation & Interpolation (`48 kHz ↔ 24 kHz`, `-83 dB` stopband, `30` samples total filter delay) + 35 Hz 2nd-order Butterworth subsonic HPF with strict Bin 0/1 zero clamp.
   - Palindromic Radix-`(4,4,2,4,4)` 512-pt complex FFT -> 1024-pt real FFT (`Δf = 23.44 Hz`), balanced across 64-frame callbacks (`Stage 0`: FFT + Peak Phase-Lock + envelope precompute, `Stage 1+2`: 4-pt LUT Scatter + smoothed Clarity + Inv-FFT + OLA) for `28.2%` peak CPU.
   - Asymmetric analysis window (`n_c = N - M/2`) paired with an exact `3.0x` COLA-normalized `M = 192` synthesis tail (`476` samples DSP delay) avoids chop modulation and inter-harmonic leakage.
2. **Scaled Identity Phase Locking & 4-Point Window-Matched Sub-Bin Kernel**
   - Tracks spectral partials down to `-50 dB` with continuous neighborhood phase propagation and guards tightly spaced chord/harmonic valley collisions (`<= 7` bins), scattering via precomputed `65x4` normalized Hann-windowed Sinc LUTs (`zero trig/div` in the audio path).
3. **Guitar-Focused Enhancements**
   - **`CLARITY` (`0–100%`)**: Band-limited, temporally smoothed (`~15 ms` IIR) 18-band spectral envelope compensation strictly within `120 Hz – 6.5 kHz` (`Bins 5..278`), preserving clean low-end fundamentals without gain pumping.
   - **`ATTACK` (`0–100%`)**: True envelope-gated spectral-flux transient detection (`~48 ms` re-arm cooldown) resets high-frequency synthesis phase coherently only on genuine pick/chord attacks, eliminating sustain chopping.
   - **`O+D` (Octave + Dry)**: Blends `-1 OCT` (`-12 st`, `0.68x`) with `476`-sample latency-compensated dry audio (`0.58x`) for tight sub-octave doubling.

> Detailed technical algorithm specification: [`ITG_DROP_Algorithm_Specification_v0.5.0.pdf`](ITG_DROP_Algorithm_Specification_v0.5.0.pdf)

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
