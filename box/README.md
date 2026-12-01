# ITG DROP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**App ID:** `org.itg.drop-box`  
**DSP Dependency:** `org.itg.drop-dsp` (`0.7.1`)  
**Version:** `0.7.1` (Resona Platform API 1)  
**License:** GNU General Public License v3.0 (GPL-3.0, per Resona SDK 1.0.0)

| GUITAR Mode | BASS Mode |
| :---: | :---: |
| ![ITG DROP Guitar Screen](images/screen.png) | ![ITG DROP Bass Screen](images/screen_bass.png) |

A dedicated polyphonic drop-tuning pedal Box App for Resona Box combining the **v0.7.1 C++17 Hybrid Dual-Band 48 kHz Polyphonic STFT** DSP engine (`LF < 375 Hz @ 24 kHz N=2048` + `HF >= 375 Hz @ 48 kHz N=2048`, `GUITAR` & `BASS` dual modes, exact `12.44 ms` / `597`-sample nominal DSP delay), ITG boot splash, 9-segment instrument arc gauge, large **`GUITAR` / `BASS`** header mode badge, dual rotary rings (`CLARITY` & `ATTACK`), configurable `LATCH` / `MOMENT` footswitch operation, crimson status LED feedback, and external MIDI control.

## Included audio algorithm

- **ITG DROP DSP** `0.7.1` (`org.itg.drop-dsp`) — **must be installed** into the Resona Box sound module bank before launching **ITG DROP** (falls back to any installed version of `org.itg.drop-dsp` if `0.7.1` is absent; otherwise prompts `INSTALL ITG DROP DSP (0.7.1)`).

## Instrument Modes (`GUITAR` / `BASS`)

Hold the **Upper Encoder (`SELECTOR`)** for **`550 ms`** to toggle between `GUITAR` and `BASS` mode at any time without releasing into a short-press click:

| Mode Badge | Engine Config | Optimized For | Header Color |
| :--- | :--- | :--- | :--- |
| **`GUITAR`** | Dual-Band `N=2048`: LF `<375 Hz` (`24 kHz`, Tukey `r=1536`, `11.72 Hz/bin`) + HF `>=375 Hz` (`48 kHz`, Hann `r=1792`, `12.00 kHz` BW), `45 Hz` HPF | Polyphonic chord clarity (`Epow/Em/Amaj/Gchd`) with razor-sharp pick attacks (eliminating short-delay temporal smear) and `-59 to -65 dB` ASR | Cyan (`#00C3EB`) |
| **`BASS`** | Dual-Band `N=2048`: LF `<375 Hz` (`24 kHz`, Hann `r=1920`, `11.72 Hz/bin`) + HF `>=375 Hz` (`48 kHz`, Hann `r=1792`, `7.97 kHz` BW), `22 Hz` HPF | 4-string `E1` (`41.2 Hz`), 5-string `B0` (`30.9 Hz`) sustain & crisp pick/slap attack clarity | Amber (`#FFB014`) |

- Both modes maintain **`597` samples (`12.44 ms`)** exact sample-aligned DSP delay and clear the synthesis overlap rings safely on toggle with a smooth 3 ms crossfade.

## Drop Steps (`-1` to `O+D`)

| Step | Label | Interval | Notes |
| :--- | :--- | :--- | :--- |
| `0` – `6` | `-1` .. `-7` | `-1` to `-7` semitones | Polyphonic semitone drop down-tuning |
| `7` | `OCT` | `-12` semitones | Full octave down |
| `8` | `O+D` | `-12` semitones + Dry | Octave down mixed with `597`-sample latency-aligned dry signal |

## Encoder & Footswitch Controls

On Resona Box, **upper** refers to Encoder 1 (`SELECTOR`) and **lower** refers to Encoder 2 (`CUSTOMIZE`).

| Control | Action |
| :--- | :--- |
| **Upper Encoder (`SELECTOR`) Turn** | Step through the 9 drop intervals (`-1` .. `-7`, `OCT`, `O+D`) |
| **Upper Encoder (`SELECTOR`) Short Press** | Cycle edit focus between **`CLARITY`**, **`ATTACK`**, and **`SW MODE`** |
| **Upper Encoder (`SELECTOR`) Long Press (`550 ms`)** | Toggle **`GUITAR ↔ BASS`** mode immediately (release click suppression prevents accidental focus change) |
| **Lower Encoder (`CUSTOMIZE`) Turn** | Adjust focused setting (`CLARITY` / `ATTACK` `0–100%` in `5%` steps, or toggle `LATCH ↔ MOMENT`) |
| **Lower Encoder (`CUSTOMIZE`) Click / Key** | Toggle `ACTIVE ↔ BYPASS` (`LATCH`) or engage while held (`MOMENT`) |
| **RGB Status LED** | Crimson red when `ACTIVE`; off when `BYPASS` |

All user parameters (`DROP STEP`, `CLARITY`, `ATTACK`, `SW MODE`, `INST MODE`, and `BYPASS` in `LATCH` mode) persist automatically across power cycles via Resona `app_store` (`DRP1`).

## External MIDI Control

| MIDI Message | Function | Value Mapping |
| :--- | :--- | :--- |
| **CC #80** | Effect ON / OFF | `>= 64` = Active, `<= 63` = Bypass (consecutive `>= 64` toggles in `LATCH` mode) |
| **CC #81** | Direct Drop Step | `0–127` divided cleanly across the 9 steps (`-1` .. `O+D`) |
| **Program Change `0–8`** | Instant Drop Recall | `PC 0` = `-1` .. `PC 7` = `OCT`, `PC 8` = `O+D` |

## Building & Deploying

1. Build, check, and import **`org.itg.drop-dsp` (`0.7.1`)** into the Resona Box sound module bank first (see `../itg_drop_dsp/README.md`).
2. Build and install **`ITG DROP` (`0.7.1`)**:

```powershell
resona-lab app build .
resona-lab app install .
```
