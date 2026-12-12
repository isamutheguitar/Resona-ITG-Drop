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
// DropDsp.hpp: v0.8.5 C++17 Templated 48kHz Hybrid Polyphonic Drop Shifter.
//   Architecture:
//   - GUITAR mode: Dual-Band MR-STFT (LF < 375 Hz @ 24 kHz N=2048 + HF >= 375 Hz @ 48 kHz N=2048, 597 samp / 12.44 ms)
//   - BASS mode: Full-band 48 kHz pitch-synchronized WSOLA (15 Hz HPF, division-free early 1*T lock, 128-samp idle hold, 8 ms Hann xfade, int+frac Hermite)
//   - Static memory layout (no dynamic allocation), 129x8 Blackman-Sinc LUT, 32-band Bark formant / CLARITY shelf.
#ifndef DROP_DSP_HPP
#define DROP_DSP_HPP

#include <stdint.h>
#include "params.h"

#ifndef ITG_DROP_BENCH_PASSTHROUGH
#define ITG_DROP_BENCH_PASSTHROUGH 0
#endif

class DropDsp {
public:
    static constexpr uint32_t kMaxN = 2048u;
    static constexpr uint32_t kMaxHalfN = kMaxN / 2u;   // 1024
    static constexpr uint32_t kHfM = 512u;
    static constexpr uint32_t kHfH = 128u;
    static constexpr uint32_t kHfOlaCap = 1024u;
    static constexpr uint32_t kHfSpecMax = 512u;        // 12.00 kHz @ N=2048, 48 kHz
    static constexpr uint32_t kHfBufCap = 516u;         // >= kHfSpecMax + 4

    static constexpr uint32_t kLfM = 256u;
    static constexpr uint32_t kLfH = 64u;
    static constexpr uint32_t kLfOlaCap = 512u;
    static constexpr uint32_t kLfSpecMax = 40u;         // ~469 Hz @ N=2048, 24 kHz
    static constexpr uint32_t kLfBufCap = 48u;          // >= kLfSpecMax + 8

    static constexpr uint32_t kXoLfEnd = 32u;           // 32 * 11.71875 Hz = 375.0 Hz
    static constexpr uint32_t kXoHfStart = 16u;         // 16 * 23.43750 Hz = 375.0 Hz
    static constexpr uint32_t kHbDelay48k = 22u;        // Aligned LF(574+23=597) vs HF(575+22=597)
    static constexpr uint32_t kMaxDryCap = 1024u;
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
    struct SincBin {
        int16_t m0;
        uint16_t kidx;
    };

    struct SwapPair {
        uint16_t a;
        uint16_t b;
    };

    template <uint32_t OlaCap, uint32_t BufCap>
    struct BandState {
        float in_ring[kMaxN];
        uint32_t in_wr;
        float ola_ring[OlaCap];
        uint32_t ola_rd;
        uint32_t hop_cnt;

        SincBin lut_bin[BufCap];
        float spec_buf_re[2][BufCap];
        float spec_buf_im[2][BufCap];
        float mag_buf[2][BufCap];
        float synth_angle[BufCap];
        uint8_t hist_idx;
        uint8_t mode_warmup;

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
        float stage_k0_exact;
        uint16_t stage_roi_s[kMaxPeaks];
        uint16_t stage_roi_e[kMaxPeaks];
        float stage_rot_re[kMaxPeaks];
        float stage_rot_im[kMaxPeaks];
    };

    using LfBand = BandState<kLfOlaCap, kLfBufCap>;
    using HfBand = BandState<kHfOlaCap, kHfBufCap>;

    template <bool IsLf>
    auto &band_state() {
        if constexpr (IsLf) return lf;
        else return hf;
    }

    template <bool IsLf>
    const float *active_wa() const {
        if constexpr (IsLf) return (inst_mode == MODE_BASS) ? wa_lf_bass : wa_lf_guitar;
        else return wa_hf;
    }

    template <bool IsLf, bool IsBass>
    const float *mode_ws() const {
        if constexpr (IsLf) {
            if constexpr (IsBass) return ws_lf_bass;
            else return ws_lf_guitar;
        } else {
            if constexpr (IsBass) return ws_hf_bass;
            else return ws_hf_guitar;
        }
    }

    void init_tables();
    void reset_for_mode_switch();
    void rebuild_step_lut();

    template <bool IsLf, bool IsBass>
    void rebuild_step_lut_band();

    template <bool IsLf>
    void reset_band_full();

    template <bool IsLf>
    void reset_band_fast();

    template <bool Inverse>
    void fft_complex_1024(float *re, float *im) const;

    template <bool IsLf, bool IsBass>
    void run_main_stage0();

    template <bool IsLf, bool IsBass>
    void run_main_stage1();

    template <bool IsLf>
    void run_stage0_fft();

    template <bool IsLf, bool IsBass>
    void run_stage1_peaks();

    template <bool IsLf, bool IsBass>
    void run_stage2_scatter();

    template <bool IsLf, bool IsBass>
    void run_stage3_ifft_ola();

    template <bool IsBass>
    void process_mode(const float *in, float *out, uint32_t frames);

    void process_bass_wsola(const float *in, float *out, uint32_t frames);
    void reset_bass_wsola();
    void update_bass_clarity_coeff();
    uint32_t bass_find_best_jump(uint32_t pos1_abs, float cur_lag, bool force, bool &corr_ok) const;

    static constexpr uint32_t kBassBufSize = 4096u;
    static constexpr uint32_t kBassBufMask = kBassBufSize - 1u;
    static constexpr uint32_t kBassDecim = 8u;                       // 48 kHz -> 6 kHz
    static constexpr uint32_t kBassLpSize = kBassBufSize / kBassDecim; // 512
    static constexpr uint32_t kBassLpMask = kBassLpSize - 1u;
    static constexpr uint32_t kBassFadeLen = 384u;                   // 8 ms Hann crossfade @ 48 kHz
    static constexpr float kBassIdleLag = 128.0f;                    // 2.67 ms idle/attack lag @ 48 kHz

    struct BassWsolaState {
        float ring[kBassBufSize];
        float lp_ring[kBassLpSize];
        uint32_t wr;
        uint32_t lp_wr;
        uint32_t lp_cnt;
        uint32_t xf_pos;
        uint32_t cooldown;
        uint32_t silent_cnt;
        float lp_state;
        float lp_acc;
        float lag;
        float lag2;
        bool in_xfade;
        bool warm;
        float env_fast;
        float env_slow;
        float hpf_z1, hpf_z2;
        float pres_z1, pres_z2;
    };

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

    // 2nd-order Butterworth HPFs (48 kHz for HF, 24 kHz for LF)
    float hpf_hf_g[5], hpf_hf_b[5];     // [b0, b1, b2, a1, a2]
    float hpf_lf_g[5], hpf_lf_b[5];
    float hpf_hf_z1, hpf_hf_z2;
    float hpf_lf_z1, hpf_lf_z2;

    // Bass WSOLA biquad tables & state (48 kHz)
    float bass_hpf_15[5];
    float bass_pres_coeff[5];
    float bass_lp_coeff;
    float bass_fade_lut[kBassFadeLen];

    // 23-tap Blackman-Harris Halfband 2x down/upsampler & HF delay alignment
    float hb_h[6];
    float hb_down_ring[32];
    uint32_t hb_down_wr;
    float hb_up_ring[32];
    uint32_t hb_up_wr;
    uint32_t hb_phase;
    float lf_odd_hold;

    float hf_del_ring[32];
    uint32_t hf_del_wr;

    // Precomputed immutable tables (shared between LF and HF -> zero mode-switch spike)
    float twid_cos[kMaxN];
    float kernel_lut[kKernelLutN + 1u][8];
    float wa_lf_guitar[kMaxN];
    float wa_lf_bass[kMaxN];
    float wa_hf[kMaxN];
    float ws_lf_guitar[kLfM];
    float ws_lf_bass[kLfM];
    float ws_hf_guitar[kHfM];
    float ws_hf_bass[kHfM];
    SwapPair bitrev_swaps[kMaxHalfN / 2u];
    uint32_t num_bitrev_swaps;

    // Shared FFT work buffers (never used concurrently across LF/HF stage calls)
    float out_re[kMaxHalfN];
    float out_im[kMaxHalfN];

    LfBand lf;
    HfBand hf;
    BassWsolaState bass;
};

#endif
