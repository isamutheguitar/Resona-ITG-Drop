# ITG DROP DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**Sound Module ID:** `org.itg.drop-dsp`  
**Version:** `0.7.1` (Resona Platform ABI 2, 48 kHz Native, C++17 Templated Hybrid Dual-Band)  
**License:** GNU General Public License v3.0 (GPL-3.0, per Resona SDK 1.0.0)

![ITG DROP DSP screen](images/screen.png)

A high-headroom 48 kHz native polyphonic drop-tuning DSP engine for the LIVTRA Resona Box, engineered to down-tune chords and single-note riffs cleanly from `-1` to `-7` semitones, `-1 OCT` (`-12 st`), or `O+D` (Octave + Dry).  
In **v0.7.1**, `ITG DROP DSP` upgrades to a **C++17 Hybrid Dual-Band MR-STFT architecture** sharing a unified `N = 2048` Radix-`(4,4,4,4,4)` FFT core with **zero dynamic memory allocation** and **`597`-sample (`12.44 ms`) nominal DSP latency**:

- **LF Band (`< 375 Hz`, `24 kHz` via 23-tap Halfband FIR, `N = 2048, H = 64, M = 256`, `11.72 Hz/bin`)** — Preserves full `N = 4096`-equivalent frequency resolution for polyphonic low-end chords (`E2+B2`, `Em`, `Amaj`) and sub-50 Hz bass fundamentals (`B0 = 30.87 Hz`, `E1 = 41.20 Hz`).
- **HF Band (`>= 375 Hz`, `48 kHz` native, `N = 2048, H = 128, M = 512`, `Hann r = 1792`, `23.44 Hz/bin`)** — Uses a tight `42.7 ms` short window across pick-attack harmonics (`0.375–12.00 kHz`), eliminating the `+8 ms` post-attack dip and `+20–32 ms` delayed secondary bloom ("short-delay" temporal smear) seen in full-band `N = 4096` (`dip_bloom`: `0.35 → 0.05`) while improving upper-harmonic chord SNR (`+5.1 dB`) and lowering Resona Box CPU load by ~14–23%.

## Companion Box App

- **ITG DROP** `0.7.1` (`org.itg.drop-box`) — Recommended dedicated Box App featuring ITG boot splash, 9-segment instrument arc gauge, large **`GUITAR`** (cyan) / **`BASS`** (amber) header badge toggled via **550 ms upper-knob long-press** (click-misfire protected), dual rotary rings (`CLARITY` & `ATTACK`), `LATCH` / `MOMENT` footswitch control, crimson RGB LED feedback, persistent `app_store` settings, and external MIDI automation.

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
| `2` | `CLARITY` | `0 – 100 %` (step `5%`) | `65 %` | 32-band Bark-scaled continuous formant envelope compensation (`~35 Hz – 15.5 kHz`, crossover-guarded) |
| `3` | `ATTACK` | `0 – 100 %` (step `5%`) | `80 %` | Envelope-gated HF spectral-flux onset sync & `>= 3 kHz` transient preservation |
| `4` | `MODE` | `0..1` (`GUITAR` / `BASS`) | `0` (`GUITAR`) | Instrument profile (`GUITAR`: LF `Tukey r=1536` / `45 Hz` HPF / `12.00 kHz` BW; `BASS`: LF `Hann r=1920` / `22 Hz` HPF / `7.97 kHz` BW) with pop-free switch fade |

## Architecture Highlights (v0.7.1)

1. **Hybrid Dual-Band Polyphonic Pipeline (`597`-sample / `12.44 ms` aligned latency in both modes)**
   - **Zero-Frame-Size-Assumption Halfband Split**: Input passes sample-by-sample (`hb_phase`) through a 23-tap Blackman-Harris halfband decimator (`48 kHz → 24 kHz`), parallel `LF` (`< 375 Hz`, `11.72 Hz/bin`) + `HF` (`>= 375 Hz`, `23.44 Hz/bin`) `N = 2048` MR-STFT engines, and a 23-tap halfband interpolator (`24 kHz → 48 kHz`), phase/delay-aligned to the exact sample against `HF` (`kHbDelay48k = 22`) and `O+D` dry compensation (`597` samples). Output is bit-invariant (`0.00e+00`) across `64 / 17 / 1`-frame blocks.
   - **Sweep & Low-End Cleanliness**: Retains `v0.7.0` harmonic-safe lowest-peak $C^1$ skirt fade (`peaks[0] >= 13`) and `±4`-bin `<-14 dB` sidelobe suppression while unfolding `mag[k]` from `k = 2` in `HF` to prevent boundary-edge false peak triggers below `281 Hz`.
   - **`GUITAR` Tuning (`IsBass = false`)**: `LF` `Tukey-Hann (r = 1536)` + `HF` `Hann (r = 1792)`, `45 Hz` HPF (`@ 24 / 48 kHz`), `12.00 kHz` (`512`-bin) output bandwidth — preserves polyphonic chord clarity (`Epow 38.33 dB`, `Emin 35.93 dB`, `Amaj 40.09 dB`, `Gchd 35.03 dB`) with razor-sharp transient response (`dip_bloom: 0.35 → 0.05`).
   - **`BASS` Tuning (`IsBass = true`)**: `LF` `Hann (r = 1920)` + `HF` `Hann (r = 1792)`, `22 Hz` HPF (`B0 = 30.87 Hz → 26.00 Hz`, `E1 = 41.20 Hz → 34.75 Hz`), `~7.97 kHz` (`340`-bin) bandwidth.
2. **Reduced Static SRAM & Lower Device CPU**
   - Replacing `N = 4096` arrays with shared `N = 2048` workspace buffers (`out_re/im[1024]`, `twid_cos[2048]`, `bitrev_swaps[512]`, `BandState<Lf/Hf>`) reduces device SRAM (`fast_bytes = 160,384 B`, down from `164,992 B`; `state_size = 102,044 B`) with zero heap allocation.
3. **Verified Hardware Performance (`Resona Box`, `unit: 3160046836`, `firmware: 1.04`, `period = 5333 ticks`)**
   - **Device Load & CPU**: `entry: 97` (`org.itg.drop-box`), `faults = 0`, `tripped = false`, `last_ticks = 2493–2673` (`46.7%–50.1%` period, vs `61.4%` in `v0.7.0`), **`peak_ticks = 2788–2793` (`52.3%–52.4%` period, vs `75.9%` in `v0.7.0`)**, whole-chain `Audio 58.1%` (vs `72.4%`), `Fast RAM 236 / 491 KiB free`.
   - **Realistic Guitar Mode Hardware Loopback Benchmarks (`GUITAR`)**:
     - `-1` st: **`ASR Score = -63.48 dB`** (`RTL = 15.42 ms / 740 samples`)
     - `-3` st: **`ASR Score = -59.39 dB`** (`RTL = 14.92 ms / 716 samples`)
     - `-5` st: **`ASR Score = -65.41 dB`** (`RTL = 16.60 ms / 797 samples`)

> Technical specifications: [`ITG_DROP_Algorithm_Specification_v0.7.1.md`](ITG_DROP_Algorithm_Specification_v0.7.1.md) (and [`v0.7.0`](ITG_DROP_Algorithm_Specification_v0.7.0.md))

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
