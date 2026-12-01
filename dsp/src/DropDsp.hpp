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
// DropDsp.hpp: v0.7.1 C++17 Templated 48kHz Native Polyphonic Drop Shifter.
//   - Guitar Mode : N=4096, H=128, M=512 (4.0x COLA, 11.72Hz/bin <=9.00kHz, Tukey-Hann r=3072, 45Hz HPF, 575 samp / 11.98ms)
//   - Bass Mode   : N=4096, H=128, M=512 (4.0x COLA, 11.72Hz/bin <=7.97kHz, Hann r=3840, 22Hz HPF, 575 samp / 11.98ms)
//   - Shared static workspace (no dynamic allocation), 129x8 Blackman-Sinc LUT, 32-band Bark formant.
#ifndef DROP_DSP_HPP
#define DROP_DSP_HPP

#include <stdint.h>
#include "params.h"

#ifndef ITG_DROP_BENCH_PASSTHROUGH
#define ITG_DROP_BENCH_PASSTHROUGH 0
#endif

class DropDsp {
public:
    static constexpr uint32_t kMaxN = 4096u;
    static constexpr uint32_t kMaxHalfN = kMaxN / 2u;   // 2048
    static constexpr uint32_t kMaxM = 512u;
    static constexpr uint32_t kMaxOlaCap = 1024u;
    static constexpr uint32_t kMaxDryCap = 1024u;
    static constexpr uint32_t kMaxSpecMax = 768u;       // 9.00 kHz @ N=4096, 48 kHz
    static constexpr uint32_t kMaxOutZeroLen = 776u;    // > max reachable m0+4 for alpha <= 0.9439
    static constexpr uint32_t kMaxPeaks = 128u;
    static constexpr uint32_t kFormantBands = 32u;      // 32 Bark-scaled perceptual bands
    static constexpr uint32_t kKernelLutN = 128u;       // 129 x 8 contiguous Blackman-Sinc LUT (4.1 KB)

    void init(float sample_rate);
    void reset();
    void set_param(uint32_t index, float value);
    void process(const float *in, float *out, uint32_t frames);

    uint32_t latency_samples_48k() const { return total_latency_48k; }
    uint32_t current_mode() const { return inst_mode; }

private:
    void init_tables();
    void reset_for_mode_switch();
    void rebuild_step_lut();

    template <bool IsBass, uint32_t N>
    void rebuild_step_lut_mode();

    template <uint32_t HalfN>
    void fft_complex(float *re, float *im, bool inverse) const;

    template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
    void run_main_stage0();

    template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
    void run_main_stage1();

    template <bool IsBass, uint32_t N, uint32_t M>
    void run_stage0_fft();

    template <bool IsBass, uint32_t N, uint32_t H>
    void run_stage1_peaks();

    template <bool IsBass, uint32_t N, uint32_t H>
    void run_stage2_scatter();

    template <bool IsBass, uint32_t N, uint32_t M>
    void run_stage3_ifft_ola();

    template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
    void process_mode(const float *in, float *out, uint32_t frames);

    template <bool IsBass>
    inline const float *mode_wa() const {
        if constexpr (IsBass) return wa_bass;
        else return wa_guitar;
    }

    template <bool IsBass>
    inline const float *mode_ws() const {
        if constexpr (IsBass) return ws_bass;
        else return ws_guitar;
    }

    float fs;
    uint32_t total_latency_48k;

    // Parameters
    bool bypassed;
    uint32_t inst_mode;     // MODE_GUITAR (0) or MODE_BASS (1)
    uint32_t drop_step;
    float clarity_pct;
    float attack_pct;

    // Clickless 3 ms bypass/mode-switch fade & dry alignment
    float bypass_fade;
    float bypass_fade_step;
    float dry_ring[kMaxDryCap];
    uint32_t dry_wr;

    // 48 kHz 2nd-order Butterworth HPF (Guitar: 45 Hz, Bass: 22 Hz)
    float hpf_g_b0, hpf_g_b1, hpf_g_b2, hpf_g_a1, hpf_g_a2;
    float hpf_b_b0, hpf_b_b1, hpf_b_b2, hpf_b_a1, hpf_b_a2;
    float hpf_z1, hpf_z2;

    // Shared main 48 kHz STFT ring & OLA
    float in_ring[kMaxN];
    uint32_t in_wr;
    float ola_ring[kMaxOlaCap];
    uint32_t ola_rd;
    uint32_t hop_cnt;

    // Precomputed immutable tables (initialized once in init() -> zero CPU spike on mode switch)
    // twid_sin[k] == twid_cos[(k - kMaxN/4) & (kMaxN-1)], saving 16 KB fast SRAM.
    float twid_cos[kMaxN];
    float kernel_lut[kKernelLutN + 1u][8];
    float wa_guitar[kMaxN];
    float ws_guitar[kMaxM];
    float wa_bass[kMaxN];
    float ws_bass[kMaxM];
    uint16_t bitrev_4096[kMaxHalfN];

    struct SincBin {
        int16_t m0;
        uint16_t kidx;
    };
    SincBin lut_bin[kMaxSpecMax + 4u];

    // Shared spectral history & work buffers (sized for max mode N=4096)
    float spec_buf_re[2][kMaxOutZeroLen];
    float spec_buf_im[2][kMaxOutZeroLen];
    float out_re[kMaxHalfN];
    float out_im[kMaxHalfN];
    float mag_buf[2][kMaxSpecMax + 4u];
    float synth_angle[kMaxSpecMax + 4u];
    uint8_t hist_idx;
    uint8_t mode_warmup;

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
};

#endif
