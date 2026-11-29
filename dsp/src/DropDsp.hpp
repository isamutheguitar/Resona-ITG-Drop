// Copyright (C) 2026 Isamu Sam (isamutheguitar)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
// DropDsp.hpp: v0.6.0 48kHz Native Hybrid MR-STFT Polyphonic Drop Shifter (DTCM High-Purity M=512 Build).
//   - Main Engine : 48kHz native, N=2048 (Radix-4^5), M=512 (10.67ms OLA), H=128 (2.67ms hop, exact 4.0x COLA)
//   - Low MR Guide: Parallel 12kHz N_lo=1024 (11.72 Hz/bin) distributed 4-phase STFT for bass/chord guidance
//   - Pitch Shift : Sub-bin + MR-guided same-bin phase lock ([p-2..p+2]), compact 129x8 Blackman-Sinc LUT (-70dB sidelobe)
//   - Formant/Atk : 32-band continuous smooth envelope + 2-stage load balancing (~11.98ms nominal DSP latency)
#ifndef DROP_DSP_HPP
#define DROP_DSP_HPP

#include <stdint.h>
#include "params.h"

#ifndef ITG_DROP_BENCH_PASSTHROUGH
#define ITG_DROP_BENCH_PASSTHROUGH 0
#endif

#ifndef ITG_DROP_FFT_N
#define ITG_DROP_FFT_N 2048u
#endif
#ifndef ITG_DROP_WIN_M
#define ITG_DROP_WIN_M 512u
#endif
#ifndef ITG_DROP_HOP_H
#define ITG_DROP_HOP_H 128u
#endif

class DropDsp {
public:
    // Main 48kHz STFT geometry (2-stage 64-sample interleaved pipeline, <128KB DTCM, exact 4.0x COLA)
    static constexpr uint32_t kN = ITG_DROP_FFT_N;         // 2048 real -> 1024 complex (4^5)
    static constexpr uint32_t kHalfN = kN / 2u;           // 1024
    static constexpr uint32_t kM = ITG_DROP_WIN_M;         // 512 (10.67ms Hann synthesis)
    static constexpr uint32_t kH = ITG_DROP_HOP_H;         // 128 (2.67ms hop = exact 4.0x COLA, 1 FFT/block)
    static constexpr uint32_t kOlaCap = (kM + kH <= 512u) ? 512u : 1024u;
    static constexpr uint32_t kDryCap = (kM + kH <= 512u) ? 512u : 1024u;
    static constexpr uint32_t kSpecMax = 680u;             // ~15.94 kHz @ 48 kHz
    static constexpr uint32_t kOutZeroLen = 688u;          // > max reachable m0+4 (646)
    static constexpr uint32_t kMaxPeaks = 96u;
    static constexpr uint32_t kFormantBands = 32u;         // 32 Bark-scaled bands (70Hz..15.5kHz)
    static constexpr uint32_t kKernelLutN = 128u;          // 129 x 8 contiguous Blackman-Sinc LUT (4.1 KB)

    // Parallel Low-Band High-Res MR-STFT (12 kHz domain, 4-phase distributed across hops)
    static constexpr uint32_t kLoN = 1024u;                // 11.71875 Hz/bin @ 12 kHz
    static constexpr uint32_t kLoHalfN = kLoN / 2u;        // 512
    static constexpr uint32_t kLoSpecMax = 84u;            // Up to ~984 Hz (matches main bin 42)
    static constexpr uint32_t kLoMaxPeaks = 32u;

    void init(float sample_rate);
    void reset();
    void set_param(uint32_t index, float value);
    void process(const float *in, float *out, uint32_t frames);

    uint32_t latency_samples_48k() const { return total_latency_48k; }

private:
    void init_tables();
    void rebuild_step_lut();

    void fft_1024_r4(float *re, float *im, bool inverse) const;
    void fft_512_lo(float *re, float *im) const;

    void run_lo_guide_step(uint32_t phase4);
    void run_main_stage0();
    void run_main_stage1();

    float fs;
    uint32_t total_latency_48k;

    // Parameters
    bool bypassed;
    uint32_t drop_step;
    float clarity_pct;
    float attack_pct;

    // Clickless 3 ms bypass crossfade & dry alignment
    float bypass_fade;
    float bypass_fade_step;
    float dry_ring[kDryCap];
    uint32_t dry_wr;

    // 48 kHz 35 Hz 2nd-order Butterworth HPF
    float hpf_b0, hpf_b1, hpf_b2, hpf_a1, hpf_a2;
    float hpf_z1, hpf_z2;

    // Main 48 kHz STFT ring & OLA
    float in_ring[kN];
    uint32_t in_wr;
    float ola_ring[kOlaCap];
    uint32_t ola_rd;
    uint32_t hop_cnt;

    // Precomputed windows & FFT LUTs (Main 2048-pt)
    float wa[kN];
    float ws[kM];
    float twid_cos[kN];
    float twid_sin[kN];
    uint16_t bitrev[kHalfN];
    float kernel_lut[kKernelLutN + 1u][8];

    // Compact 4B/bin index into contiguous 65x8 kernel_lut (fits inside L1 D-cache, saves 20 KB DTCM)
    struct SincBin {
        int16_t m0;
        uint16_t kidx;
    };
    SincBin lut_bin[kSpecMax + 4u];

    // Main STFT spectral history & work buffers (FFT executes in out_re/im; history only stores up to kOutZeroLen)
    float spec_buf_re[2][kOutZeroLen];
    float spec_buf_im[2][kOutZeroLen];
    float out_re[kHalfN];
    float out_im[kHalfN];
    float mag_buf[2][kSpecMax + 4u];
    float synth_angle[kSpecMax + 4u];
    uint8_t hist_idx;

    // Formant & Transient state
    float clarity_gain_sm[kFormantBands];
    float prev_hf_flux;
    float prev_total_mag;
    uint32_t transient_hold;
    uint32_t onset_cooldown;
    float stage_max_mag;
    float stage_attack;
    bool stage_in_transient;
    uint32_t stage_klim;
    uint32_t stage_n_peaks;
    uint16_t stage_roi_s[kMaxPeaks];
    uint16_t stage_roi_e[kMaxPeaks];
    float stage_rot_re[kMaxPeaks];
    float stage_rot_im[kMaxPeaks];

    // Parallel 12 kHz MR-STFT low-band guide state (11.72 Hz/bin)
    float lo_lpf_b0, lo_lpf_b1, lo_lpf_b2, lo_lpf_a1, lo_lpf_a2;
    float lo_lpf_z1, lo_lpf_z2;
    uint32_t decim4_cnt;
    float lo_ring[kLoN];
    uint32_t lo_wr;
    float lo_wa[kLoN];
    uint16_t lo_bitrev[kLoHalfN];
    float lo_fft_re[kLoHalfN];
    float lo_fft_im[kLoHalfN];
    float lo_mag[kLoSpecMax + 4u];
    float lo_peak_k48[kLoMaxPeaks];   // Sub-bin fractional peaks translated to 48kHz/2048 bin scale
    float lo_peak_amp[kLoMaxPeaks];
    uint32_t lo_n_peaks;
    uint32_t lo_sched_phase;
};

#endif
