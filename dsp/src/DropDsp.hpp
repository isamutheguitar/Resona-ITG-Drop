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
// DropDsp.hpp: v0.5.0 24kHz asymmetric-window STFT polyphonic drop-shifter (Callback-Pipelined, <64KB SRAM).
#ifndef DROP_DSP_HPP
#define DROP_DSP_HPP

#include <stdint.h>
#include "params.h"

#ifndef ITG_DROP_BENCH_PASSTHROUGH
#define ITG_DROP_BENCH_PASSTHROUGH 0
#endif

// Asymmetric STFT geometry (at internal 24 kHz rate):
//   N = 1024 (23.4375 Hz/bin)
//   M = 192  (8.00 ms synthesis, exact 3.0x COLA @ H=64 for clean harmonic isolation)
//   H = 64   (2.67 ms hop; pipeline balances Stage 0 (FFT + Peak Phase-Lock) & Stage 1+2 (Scatter + Clarity + IFFT + OLA))
#ifndef ITG_DROP_FFT_N
#define ITG_DROP_FFT_N 1024u
#endif
#ifndef ITG_DROP_WIN_M
#define ITG_DROP_WIN_M 192u
#endif
#ifndef ITG_DROP_HOP_H
#define ITG_DROP_HOP_H 64u
#endif

class DropDsp {
public:
    static constexpr uint32_t kN = ITG_DROP_FFT_N;
    static constexpr uint32_t kHalfN = kN / 2u;   // 512 complex points = 2 * 4^4
    static constexpr uint32_t kM = ITG_DROP_WIN_M;
    static constexpr uint32_t kH = ITG_DROP_HOP_H;
    static constexpr uint32_t kHbTaps = 31u;       // 31-tap linear-phase Half-band FIR (-83 dB stopband, delay=15 @48k)
    static constexpr uint32_t kHbBuf = 32u;        // Power-of-2 ring buffer >= kHbTaps
    static constexpr uint32_t kOlaCap = 512u;      // >= kM + kH power-of-2
    static constexpr uint32_t kDryCap = 1024u;     // 48kHz delay compensation ring
    static constexpr uint32_t kSpecMax = (kHalfN * 440u) / 512u;  // 440 bins (~10.31 kHz @ 24kHz)
    static constexpr uint32_t kMaxPeaks = 64u;
    static constexpr uint32_t kFormantBands = 18u; // Active Clarity bands strictly within 120 Hz .. 6.5 kHz
    static constexpr uint32_t kKernelLutN = 64u;   // 65x4 sub-bin Hann-Sinc LUT (1.04 KB; zero trig in set_param)

    enum PipeStage : uint8_t {
        PIPE_IDLE = 0,
        PIPE_WAIT_SHIFT = 1,
        PIPE_WAIT_INV = 2,
    };

    void init(float sample_rate);
    void reset();
    void set_param(uint32_t index, float value);
    void process(const float *in, float *out, uint32_t frames);

    uint32_t latency_samples_48k() const { return total_latency_48k; }

private:
    void init_tables();
    void rebuild_step_lut();
    void fft_half(float *re, float *im, bool inverse, bool do_permute = true) const;
    void real_fft_fwd(const float *x_time, float *X_re, float *X_im, float &nyq_re) const;
    void real_fft_inv(const float *Y_re, const float *Y_im, float nyq_re,
                      float *zre, float *zim) const;

    void run_stage0_fwd();
    void run_stage1_shift();
    void run_stage2_inv(uint32_t ola_lead);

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

    // 48k <-> 24k Half-band filters + 35 Hz 2nd-order Butterworth HPF (at 24 kHz)
    float dec_hist[kHbBuf];
    uint32_t dec_wr;
    uint32_t dec_phase;
    float int_hist[kHbBuf];
    uint32_t int_wr;
    float hb_odd[8];         // 8 symmetric odd taps (d = 1,3,5,7,9,11,13,15)

    float hpf_b0, hpf_b1, hpf_b2, hpf_a1, hpf_a2;
    float hpf_z1, hpf_z2;

    // 24kHz STFT analysis & OLA synthesis rings
    float in_ring[kN];
    uint32_t in_wr;
    float ola_ring[kOlaCap];
    uint32_t ola_rd;
    uint32_t hop_cnt;

    // Pipeline state machine across callbacks
    PipeStage pipe_stage;
    uint32_t pipe_delay_24k;

    // Precomputed windows & FFT LUTs
    float wa[kN];
    float ws[kM];
    float twid_cos[kN];      // Full [0, 2*pi) LUT for zero-branch twiddles & fast sincos
    float twid_sin[kN];
    uint16_t bitrev[kHalfN];
    float kernel_lut[kKernelLutN + 1u][4];

    // Precomputed 4-point window-matched sub-bin kernel & phase step LUT for active drop_step
    int16_t lut_m0[kSpecMax + 2u];
    float lut_w0[kSpecMax + 2u];
    float lut_w1[kSpecMax + 2u];
    float lut_w2[kSpecMax + 2u];
    float lut_w3[kSpecMax + 2u];
    float lut_alpha_omega[kSpecMax + 2u];

    // STFT spectral & stage-handoff static buffers (<64 KB total State)
    float spec_buf_re[2][kHalfN];
    float spec_buf_im[2][kHalfN];
    float out_re[kHalfN];
    float out_im[kHalfN];
    float ifft_re[kHalfN];
    float ifft_im[kHalfN];
    float mag_buf[2][kSpecMax + 2u];
    float synth_angle[kSpecMax + 2u];
    uint8_t hist_idx;

    float stage_env_in[kFormantBands];
    float clarity_gain_sm[kFormantBands];
    float stage_rot_re[kMaxPeaks];
    float stage_rot_im[kMaxPeaks];
    uint16_t stage_roi_start[kMaxPeaks];
    uint16_t stage_roi_end[kMaxPeaks];
    uint16_t stage_peaks[kMaxPeaks];
    uint32_t stage_n_peaks;
    float stage_max_mag;
    bool stage_in_transient;
    bool stage_onset_trig;
    float prev_hf_flux;
    float prev_total_mag;
    uint32_t transient_hold;
    uint32_t onset_cooldown;
};

#endif
