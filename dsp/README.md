# ITG DROP DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**Sound Module ID:** `org.itg.drop-dsp`  
**Version:** `0.7.0` (Resona Platform ABI 2, 48 kHz Native, C++17 Templated)  
**License:** GNU General Public License v3.0 (GPL-3.0, per Resona SDK 1.0.0)

![ITG DROP DSP screen](images/screen.png)

A high-headroom 48 kHz native polyphonic drop-tuning DSP engine for the LIVTRA Resona Box, engineered to down-tune chords and single-note riffs cleanly from `-1` to `-7` semitones, `-1 OCT` (`-12 st`), or `O+D` (Octave + Dry).  
In **v0.7.0**, the STFT engine is C++17-templated (`template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>`) with compile-time optimization (`if constexpr`) to support dual `N = 4096` native instrument modes with identical **`11.98 ms` (`575`-sample) nominal DSP latency** and zero dynamic memory allocation:

- **GUITAR Mode** (`N = 4096, H = 128, M = 512`, `4.0x` COLA, `11.72 Hz/bin` native resolution, Tukey-Hann `r = 3072` window, `9.00 kHz` bandwidth, `45 Hz` HPF, chord-safe peak picking)
- **BASS Mode** (`N = 4096, H = 128, M = 512`, `4.0x` COLA, `11.72 Hz/bin` native resolution, Hann `r = 3840` window, `~7.97 kHz` bandwidth, `22 Hz` HPF for 5-string `B0 = 30.87 Hz` / 4-string `E1 = 41.20 Hz`)

## Companion Box App

- **ITG DROP** `0.7.0` (`org.itg.drop-box`) — Recommended dedicated Box App featuring ITG boot splash, 9-segment instrument arc gauge, large **`GUITAR`** (cyan) / **`BASS`** (amber) header badge toggled via **550 ms upper-knob long-press** (click-misfire protected), dual rotary rings (`CLARITY` & `ATTACK`), `LATCH` / `MOMENT` footswitch control, crimson RGB LED feedback, persistent `app_store` settings, and external MIDI automation.

## Encoder controls (standalone module UI)

When opened directly inside a factory chain or standalone sound module slot (`BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`, `MODE`):

| Mode | Turn upper | Press upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- |
| **MODULE** | Select tile (`BYPASS` .. `MODE`) | Toggle edit focus | Adjust selected parameter | Toggle `ACTIVE ↔ BYPASS` | Reset selected parameter to default |

## Parameters

| Index | Name | Range | Default | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0` | `BYPASS` | `0..1` (`ACTIVE` / `BYPASS`) | `0` (`ACTIVE`) | Zero-latency dry bypass with 3 ms clickless crossfade |
| `1` | `DROP STEP` | `0..8` (`-1` .. `-7`, `OCT`, `O+D`) | `2` (`-3`) | Polyphonic down-shift step (`-1` to `-7` st, `-12 st`, or `-12 st + Dry`) |
| `2` | `CLARITY` | `0 – 100 %` (step `5%`) | `65 %` | 32-band Bark-scaled continuous formant envelope compensation (`~35 Hz – 7.73 kHz+`) |
| `3` | `ATTACK` | `0 – 100 %` (step `5%`) | `80 %` | Envelope-gated HF spectral-flux onset sync & transient preservation |
| `4` | `MODE` | `0..1` (`GUITAR` / `BASS`) | `0` (`GUITAR`) | Instrument profile (`GUITAR`: `N=4096` Tukey-Hann / `45 Hz` HPF, `BASS`: `N=4096` Hann / `22 Hz` HPF) with pop-free switch fade & `ola_ring` reset |

## Architecture Highlights (v0.7.0)

1. **C++17 Templated Unified `N = 4096` Polyphonic Pipeline (`575`-sample / `11.98 ms` DSP delay in both modes)**
   - **Block-Entry Mode Dispatch**: [`DropDsp::process()`](src/DropDsp.cpp) dispatches once per audio block to `process_mode<false, 4096u, 128u, 512u>` (`GUITAR`) or `process_mode<true, 4096u, 128u, 512u>` (`BASS`) with zero per-sample mode branches inside the audio loop.
   - **High-Resolution Chord Separation (`Δf = 11.72 Hz/bin` @ 48 kHz)**: Both modes run native `N = 4096, H = 128, M = 512` (`4.0x` COLA) via a fused constant-twiddle Radix-`4+4` (`16`-pt) + register-resident Radix-`8` (`128`-pt) `Palindromic Radix-(4,4,8,4,4)` core, fused Real-FFT unpack + magnitude scan, and sub-fundamental ROI skirt capping (`roi_s >= p - 3` for `p > 5`). Eliminates the low-end chord intermodulation mud seen in `N = 2048` (`E2+B2` power-chord low-band SNR `-0.02 dB → +21.12 dB`).
   - **GUITAR Tuning (`IsBass = false`)**: `Tukey-Hann (r = 3072)` analysis window for clean close-interval chord separation (A-major tight 3rds `+10.38 dB`, Em 6-string `+19.27 dB`), `45 Hz` Butterworth HPF, `64`-peak budget (`kRelFloorRatio = 3e-3f`), `9.00 kHz` (`768`-bin) bandwidth, and `k >= 52` (`>= 609 Hz`) shallow-valley merge threshold.
   - **BASS Tuning (`IsBass = true`)**: `Hann (r = 3840)` analysis window, `22 Hz` Butterworth HPF preserving 5-string `B0` (`30.87 Hz`) / 4-string `E1` (`41.20 Hz`), `48`-peak budget (`kRelFloorRatio = 5e-3f`), `~7.97 kHz` (`680`-bin) bandwidth, and `k >= 30` (`>= 351 Hz`) shallow-valley M-split chirp merge.
2. **Compact Static Shared Memory & Pop-Free Mode Switching**
   - All working arrays, window tables, shared `bitrev_4096[2048]`, and `129 x 8` Blackman-Sinc LUTs (`state_size = 129,088 B`, `.rpk = 20,700 B`, `code_used = 20,224 B`) are statically allocated inside `DropDsp` with zero heap allocation.
   - Mode switching executes lightweight O(M) `ola_ring` clearing (`zero_floats` with `no-tree-loop-distribute-patterns`, avoiding SDK byte-`memset` stalls), a 2-hop `mode_warmup` guard, and a 3 ms smooth fade-in.
3. **Verified Device Performance (`Resona Box`, `48 kHz / 64 frames`, `period = 5333 ticks`, `budget = 4266 ticks`)**
   - **GUITAR Box App (`unit: 3160046836`)**: `3767 ticks` last (`70.6%` period), **`3864 ticks` peak (`72.5%` period)**, `audio_deadline_exceeded = false`, `faults = 0`, `fast_bytes = 157,568 B` (`245,348 B` free).
   - **BASS Engine Loopback Benchmarks (`N = 4096, H = 128, M = 512`)**: ASR `-66.41 dB` (`-1`), `-62.44 dB` (`-3`), `-61.32 dB` (`-5`); RTL `14.90 ms` (`-1`), `16.44 ms` (`-3`), `16.81 ms` (`-5`).

> Full v0.7.0 technical specification: [`ITG_DROP_Algorithm_Specification_v0.7.0.md`](ITG_DROP_Algorithm_Specification_v0.7.0.md)

## Building, Checking & Deploying

```powershell
resona-lab check .
resona-lab pack build .
```

To deploy the built `.rpk` sound module (`build/org-itg-drop-dsp.rpk`) to a connected Resona Box preset slot while in safe mode:

```powershell
resona-lab app reboot --safe
resona-lab presets import --request '{\"preset\":44,\"path\":\"build\\\\org-itg-drop-dsp.rpk\",\"run\":true}'
```
