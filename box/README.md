# ITG DROP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**App ID:** `org.itg.drop-box`  
**DSP Dependency:** `org.itg.drop-dsp` (`0.8.5`)  
**Version:** `0.8.5` (Resona Platform API 1)  
**License:** GNU General Public License v3.0 (GPL-3.0, per Resona SDK 1.0.0)

| TIGHT Mode (Default) | SMOOTH Mode |
| :---: | :---: |
| ![ITG DROP Tight Screen](images/screen_bass.png) | ![ITG DROP Smooth Screen](images/screen.png) |

A dedicated drop-tuning pedal Box App for Resona Box built on **ITG DROP DSP `v0.8.5`** — defaulting to **`TIGHT`** (**Low-CPU / Low-Latency Full-Band 48 kHz Pitch-Synchronized WSOLA**, `4.5%` avg / `14.9%` peak device CPU, `~5.8 ms` impulse / `~14–17 ms` playing RTL, clean sub-bass weight without ghost overtones or runtime crackle) and toggling anytime to **`SMOOTH`** (**Hybrid Dual-Band 48 kHz Polyphonic MR-STFT**, `597`-sample / `12.44 ms` latency), wrapped in an ITG boot splash, 9-segment arc gauge, **`SMOOTH` / `TIGHT`** header badge, dual rotary rings (`CLARITY` & `ATTACK`), configurable `LATCH` / `MOMENT` footswitch operation, crimson status LED, and external MIDI control.

## Included audio algorithm

- **ITG DROP DSP** `0.8.5` (`org.itg.drop-dsp`) — **must be installed** into the Resona Box sound module bank before launching **ITG DROP** (falls back to any installed version of `org.itg.drop-dsp` if `0.8.5` is absent; otherwise prompts `INSTALL ITG DROP DSP (0.8.5)`).

## Voicing Modes (`SMOOTH` / `TIGHT`)

Hold the **Upper Encoder (`SELECTOR`)** for **`550 ms`** to toggle between `SMOOTH` and `TIGHT` mode at any time without releasing into a short-press click:

| Mode Badge | Engine Architecture | Optimized For | Header Color |
| :--- | :--- | :--- | :--- |
| **`SMOOTH`** | Dual-Band MR-STFT (`N=2048`: LF `<375 Hz` @ `24 kHz`, `11.72 Hz/bin` + HF `>=375 Hz` @ `48 kHz`, `Hann r=1792`, `45 Hz` HPF, `597`-sample latency) | Polyphonic chord clarity (`Epow`, `Em`, `Amaj`) & crisp pick attacks (`-59 to -65 dB` hardware ASR) | Cyan (`#00C3EB`) |
| **`TIGHT`** | Low-CPU / Low-Latency Full-Band `48 kHz` Pitch-Synchronized WSOLA (`15 Hz` HPF, `128`-sample idle/attack hold, division-free earliest-`1*T` correlation, `8 ms` Hann splice, ULP-safe Hermite read, flat low end) | Snappy feel (`~5.8 ms` impulse / `~14–17 ms` playing RTL) at `4.5%` avg / `14.9%` peak CPU, heavy low-end & single-note riffs with zero ghost overtones | Amber (`#FFB014`) |

- Switching modes clears DSP state via `reset_for_mode_switch()` cleanly with zero heap allocation.

## Drop Steps (`-1` to `O+D`)

| Step | Label | Interval | Notes |
| :--- | :--- | :--- | :--- |
| `0` – `6` | `-1` .. `-7` | `-1` to `-7` semitones | Down-tuning semitone steps |
| `7` | `OCT` | `-12` semitones | Full octave down |
| `8` | `O+D` | `-12` semitones + Dry | Octave down mixed with `597`-sample (`12.44 ms`) delay-aligned dry signal |

## Encoder & Footswitch Controls

On Resona Box, **upper** refers to Encoder 1 (`SELECTOR`) and **lower** refers to Encoder 2 (`CUSTOMIZE`).

| Control | Action |
| :--- | :--- |
| **Upper Encoder (`SELECTOR`) Turn** | Step through the 9 drop intervals (`-1` .. `-7`, `OCT`, `O+D`) |
| **Upper Encoder (`SELECTOR`) Short Press** | Cycle edit focus between **`CLARITY`**, **`ATTACK`**, and **`SW MODE`** |
| **Upper Encoder (`SELECTOR`) Long Press (`550 ms`)** | Toggle **`SMOOTH ↔ TIGHT`** mode immediately (`TIGHT` default; release click suppression prevents accidental focus change) |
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

1. Build, check, and import **`org.itg.drop-dsp` (`0.8.5`)** into the Resona Box sound module bank first (see `../dsp/README.md`).
2. Build and install **`ITG DROP` (`0.8.5`)**:

```powershell
resona-lab app build .
resona-lab app install .
```
