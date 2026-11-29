# ITG DROP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**App ID:** `org.itg.drop-box`  
**DSP Dependency:** `org.itg.drop-dsp` (`0.6.0`)  
**Version:** `0.6.0` (Resona Platform API 1)  

![ITG DROP Box App Screen](images/screen.png)

A dedicated polyphonic drop-tuning pedal app for Resona Box combining the **v0.6.0 48 kHz Native Hybrid MR-STFT** DSP engine (`11.98 ms` / `575`-sample nominal DSP latency, `~15.94 kHz` bandwidth, `< 128 KB` DTCM fast-SRAM residency, `+20.8 dB` cleaner low-end SFDR), ITG boot splash, 9-segment instrument arc gauge, dual rotary rings (`CLARITY` & `ATTACK`), configurable `LATCH` / `MOMENT` footswitch operation, crimson status LED feedback, and external MIDI control.

## Included audio algorithm

- **ITG DROP DSP** `0.6.0` (`org.itg.drop-dsp`) — **must be installed** into the Resona Box sound module bank before launching **ITG DROP** (otherwise the footer prompts `INSTALL ITG DROP DSP (0.6.0)`).

## Drop Steps (`-1` to `O+D`)

| Step | Label | Interval | Notes |
| :--- | :--- | :--- | :--- |
| `0` – `6` | `-1` .. `-7` | `-1` to `-7` semitones | Polyphonic semitone drop down-tuning |
| `7` | `OCT` | `-12` semitones | Full octave down |
| `8` | `O+D` | `-12` semitones + Dry | Octave down mixed with `575`-sample latency-aligned dry guitar |

## Encoder & Footswitch Controls

On Resona Box, **upper** refers to Encoder 1 (`SELECTOR`) and **lower** refers to Encoder 2 (`CUSTOMIZE`).

| Control | Action |
| :--- | :--- |
| **Upper Encoder (`SELECTOR`) Turn** | Step through the 9 drop intervals (`-1` .. `-7`, `OCT`, `O+D`) |
| **Upper Encoder (`SELECTOR`) Click** | Cycle edit focus between **`CLARITY`**, **`ATTACK`**, and **`SW MODE`** |
| **Lower Encoder (`CUSTOMIZE`) Turn** | Adjust focused setting (`CLARITY` / `ATTACK` `0–100%` in `5%` steps, or toggle `LATCH ↔ MOMENT`) |
| **Lower Encoder (`CUSTOMIZE`) Click / Key** | Toggle `ACTIVE ↔ BYPASS` (`LATCH`) or engage while held (`MOMENT`) |
| **RGB Status LED** | Crimson red when `ACTIVE`; off when `BYPASS` |

All user parameters (`DROP STEP`, `CLARITY`, `ATTACK`, `SW MODE`, and `BYPASS` in `LATCH` mode) persist automatically across power cycles via Resona `app_store` (`DRP1`).

## External MIDI Control

| MIDI Message | Function | Value Mapping |
| :--- | :--- | :--- |
| **CC #80** | Effect ON / OFF | `>= 64` = Active, `<= 63` = Bypass (consecutive `>= 64` toggles in `LATCH` mode) |
| **CC #81** | Direct Drop Step | `0–127` divided cleanly across the 9 steps (`-1` .. `O+D`) |
| **Program Change `0–8`** | Instant Drop Recall | `PC 0` = `-1` .. `PC 7` = `OCT`, `PC 8` = `O+D` |

## Building & Deploying

1. Build, check, and import **`org.itg.drop-dsp` (`0.6.0`)** into the Resona Box sound module bank first (see `../itg_drop_dsp/README.md`).
2. Build and install **`ITG DROP` (`0.6.0`)**:

```powershell
resona-lab app build .
resona-lab app install .
```
