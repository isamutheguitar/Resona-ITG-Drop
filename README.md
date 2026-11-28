# Resona-ITG-Drop

![ITG DROP Box App](box/images/screen.png)

Polyphonic drop-tuning **DSP Sound Module** and **Resona Box App** for the **LIVTRA Resona Box**.

Drops guitar and bass signals cleanly from `-1` to `-7` semitones, full octave (`OCT`), or latency-aligned octave + dry blend (`O+D`) at `9.92 ms` DSP latency (`~14.5 ms` device roundtrip), combining a `31`-tap linear-phase Half-Band front-end (`48 ↔ 24 kHz`), asymmetric `1024`-pt STFT (`3.0x` COLA), Scaled Identity Phase Locking (SIPL) with close-peak interference guard, `4`-pt Hann-Sinc sub-bin synthesis, band-limited `CLARITY` (`120 Hz–6.5 kHz`), and onset-gated `ATTACK` preservation.

---

## Repository Structure

```text
Resona-ITG-Drop/
├── dsp/       # Sound Module (org.itg.drop-dsp v0.5.0) & Algorithm Spec PDF
├── box/       # Companion Box App (org.itg.drop-box v0.5.0)
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for parameter mappings (`BYPASS`, `DROP STEP`, `CLARITY`, `ATTACK`), standalone UI controls, and [`dsp/ITG_DROP_Algorithm_Specification_v0.5.0.pdf`](dsp/ITG_DROP_Algorithm_Specification_v0.5.0.pdf) for the full technical specification.
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for the 9-segment arc dial, encoder focus controls (`CLARITY` / `ATTACK` / `SW: LATCH | MOMENT`), crimson LED sync, and MIDI controls (`CC #80`, `CC #81`, `PC 0–8`).

---

## Building from Source

Requires **LIVTRA Creator Lab (`resona-lab`)** with SDK Platform API 1 (`RBX1` target):

```powershell
# 1. Build, Check & Pack DSP Sound Module (.rpk)
cd dsp
resona-lab build .
resona-lab check .
resona-lab pack build .

# 2. Build Companion Box App (.rpk)
cd ../box
resona-lab app build .
```

Install `org-itg-drop-dsp.rpk` into the Resona Box sound module bank first, then install `org-itg-drop-box.rpk` onto your Resona Box.

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE`](LICENSE) for the complete license text.  
Built against the [Resona SDK](https://github.com/LIVTRA-Audio/resona-sdk) (GPL-3.0).
