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
// DropDsp.cpp: v0.5.0 Callback-Pipelined 24kHz STFT Polyphonic Drop Shifter.
#include "DropDsp.hpp"
#include <resona/math.h>

namespace {

constexpr float kTwoPi = 6.28318530717959f;
constexpr float kPi = 3.14159265358979f;
constexpr float kInvTwoPi = 1.0f / kTwoPi;

inline float absf(float x)
{
    return x < 0.0f ? -x : x;
}

inline float clampf(float x, float lo, float hi)
{
    if (!(x == x)) return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

inline float wrap_pi(float a) __attribute__((always_inline));
inline float wrap_pi(float a)
{
    const float k = static_cast<float>(static_cast<int32_t>(a * kInvTwoPi + (a >= 0.0f ? 0.5f : -0.5f)));
    return a - k * kTwoPi;
}

inline float fast_inv_sqrtf(float x) __attribute__((always_inline));
inline float fast_inv_sqrtf(float x)
{
    // 2 Newton-Raphson iterations in hardware FPU (~8 cycles total vs ~35 for fsqrt+fdiv)
    union { float f; uint32_t i; } u = { x };
    u.i = 0x5f3759dfu - (u.i >> 1u);
    float y = u.f;
    const float xhalf = 0.5f * x;
    y = y * (1.5f - xhalf * y * y);
    y = y * (1.5f - xhalf * y * y);
    return y;
}

inline void lut_sincos(float angle_rad, const float *tc, const float *ts, uint32_t n_mask,
                       float &out_c, float &out_s)
{
    // Scale [0, 2*pi) -> [0, kN) cleanly via single bitmask
    const float scaled = angle_rad * (static_cast<float>(n_mask + 1u) * kInvTwoPi);
    const int32_t ii = static_cast<int32_t>(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
    const uint32_t idx = static_cast<uint32_t>(ii) & n_mask;
    out_c = tc[idx];
    out_s = ts[idx];
}

inline float fast_atan2f(float y, float x) __attribute__((always_inline));
inline float fast_atan2f(float y, float x)
{
    const float ax = absf(x);
    const float ay = absf(y);
    if (ax < 1e-12f && ay < 1e-12f) return 0.0f;
    const float mn = ax < ay ? ax : ay;
    const float mx = ax > ay ? ax : ay;
    const float a = mn / mx;
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = kPi - r;
    if (y < 0.0f) r = -r;
    return r;
}

inline float fast_hypot_l1(float re, float im)
{
    const float ar = absf(re);
    const float ai = absf(im);
    return (ar > ai) ? (ar + 0.414f * ai) : (ai + 0.414f * ar);
}

// 18 perceptual sub-bands strictly spanning 120 Hz (Bin 5) .. 6.5 kHz (Bin 278) @ 24kHz/1024pt
constexpr uint16_t kClarityEdges[DropDsp::kFormantBands + 1u] = {
    5, 7, 10, 14, 19, 25, 33, 43, 56, 72, 91, 114, 140, 168, 196, 224, 252, 278, 278
};
constexpr float kClarityInvLen[DropDsp::kFormantBands] = {
    1.0f/2.0f, 1.0f/3.0f, 1.0f/4.0f, 1.0f/5.0f, 1.0f/6.0f, 1.0f/8.0f,
    1.0f/10.0f, 1.0f/13.0f, 1.0f/16.0f, 1.0f/19.0f, 1.0f/23.0f, 1.0f/26.0f,
    1.0f/28.0f, 1.0f/28.0f, 1.0f/28.0f, 1.0f/28.0f, 1.0f/26.0f, 1.0f
};

// 31-tap linear-phase Half-band FIR odd coefficients (d = 1, 3, ..., 15; center tap = 0.5f, -83 dB stopband)
constexpr float kHbOddCoeffs[8] = {
    +0.314279478f,
    -0.094608472f,
    +0.046055479f,
    -0.023693174f,
    +0.011515419f,
    -0.004882708f,
    +0.001596846f,
    -0.000262868f,
};

}  // namespace

void DropDsp::init_tables()
{
    for (uint32_t k = 0u; k < 8u; ++k) hb_odd[k] = kHbOddCoeffs[k];

    // 35 Hz 2nd-order Butterworth HPF at internal 24 kHz rate (fs / 2)
    const float fs24 = fs * 0.5f;
    const float w0 = kTwoPi * 35.0f / fs24;
    const float cs = resona_cosf(w0);
    const float sn = resona_sinf(w0);
    const float alpha_q = sn / (2.0f * 0.70710678f);
    const float a0_inv = 1.0f / (1.0f + alpha_q);
    hpf_b0 = (0.5f * (1.0f + cs)) * a0_inv;
    hpf_b1 = -(1.0f + cs) * a0_inv;
    hpf_b2 = hpf_b0;
    hpf_a1 = (-2.0f * cs) * a0_inv;
    hpf_a2 = (1.0f - alpha_q) * a0_inv;

    // Full [0, 2*pi) cosine/sine LUT of length kN = 1024
    for (uint32_t k = 0u; k < kN; ++k) {
        const float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(kN);
        twid_cos[k] = resona_cosf(ang);
        twid_sin[k] = resona_sinf(ang);
    }

    // Palindromic Radix-(4, 4, 2, 4, 4) permutation for kHalfN = 512 (exact involution: bitrev[bitrev[i]] == i)
    //   n bits: [8:7 | 6:5 | 4 | 3:2 | 1:0]  <->  i bits: [1:0 | 3:2 | 4 | 6:5 | 8:7]
    for (uint32_t i = 0u; i < kHalfN; ++i) {
        uint32_t r = (i & 3u) << 7u;
        r |= ((i >> 2u) & 3u) << 5u;
        r |= (i & 16u);
        r |= ((i >> 5u) & 3u) << 2u;
        r |= ((i >> 7u) & 3u);
        bitrev[i] = static_cast<uint16_t>(r);
    }

    // Asymmetric Analysis window wa[0..kN-1] peaking near synthesis center nc = kN - kM/2
    const uint32_t half_m = kM / 2u;
    const uint32_t nc = kN - half_m;
    for (uint32_t n = 0u; n < kN; ++n) {
        if (n < nc) {
            const float u = static_cast<float>(n) / static_cast<float>(nc);
            wa[n] = 0.5f * (1.0f - resona_cosf(kPi * u));
        } else {
            const float u = static_cast<float>(n - nc) / static_cast<float>(half_m);
            wa[n] = 0.5f * (1.0f + resona_cosf(kPi * u));
        }
    }

    // Right-aligned Hann synthesis window ws[0..kM-1] with exact COLA normalization for kH
    for (uint32_t m = 0u; m < kM; ++m) {
        const float u = static_cast<float>(m + 1u) / static_cast<float>(kM + 1u);
        ws[m] = 0.5f * (1.0f - resona_cosf(kTwoPi * u));
    }
    float colasum[kH];
    for (uint32_t r = 0u; r < kH; ++r) colasum[r] = 0.0f;
    for (uint32_t m = 0u; m < kM; ++m) {
        const uint32_t n_idx = (kN - kM) + m;
        colasum[m % kH] += wa[n_idx] * ws[m];
    }
    // Pre-fold 1.0f / kHalfN inverse FFT normalization into ws[m] to avoid 1024 multiplies per frame
    const float inv_halfn = 1.0f / static_cast<float>(kHalfN);
    for (uint32_t m = 0u; m < kM; ++m) {
        const float s = colasum[m % kH];
        if (s > 1e-6f) ws[m] = (ws[m] / s) * inv_halfn;
    }

    // Precompute 65x4 sub-bin normalized Hann-Sinc kernel LUT so set_param() uses zero trig/div in audio thread
    for (uint32_t fi = 0u; fi <= kKernelLutN; ++fi) {
        const float f = static_cast<float>(fi) / static_cast<float>(kKernelLutN);
        float w[4];
        float wsum = 0.0f;
        for (int32_t di = 0; di < 4; ++di) {
            const float u = static_cast<float>(di - 1) - f;
            const float au = absf(u);
            float kw = 0.0f;
            if (au < 1e-5f) {
                kw = 1.0f;
            } else if (au < 2.0f) {
                const float pu = kPi * au;
                const float sinc = resona_sinf(pu) / pu;
                const float win = 0.5f * (1.0f + resona_cosf(0.5f * pu));
                kw = sinc * win;
            }
            w[di] = kw;
            wsum += kw;
        }
        const float inv_sum = (wsum > 1e-6f) ? (1.0f / wsum) : 1.0f;
        kernel_lut[fi][0] = w[0] * inv_sum;
        kernel_lut[fi][1] = w[1] * inv_sum;
        kernel_lut[fi][2] = w[2] * inv_sum;
        kernel_lut[fi][3] = w[3] * inv_sum;
    }
}

void DropDsp::rebuild_step_lut()
{
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float nom_step = kTwoPi * static_cast<float>(kH) / static_cast<float>(kN);
    const float alpha_nom = alpha * nom_step;
    const float lut_scale = static_cast<float>(kKernelLutN);

    for (uint32_t k = 0u; k <= kSpecMax + 1u; ++k) {
        const float kf = static_cast<float>(k) * alpha;
        const int32_t m0 = static_cast<int32_t>(kf);
        const float f = kf - static_cast<float>(m0);
        lut_m0[k] = static_cast<int16_t>(m0);
        lut_alpha_omega[k] = static_cast<float>(k) * alpha_nom;

        // Zero-trig / zero-div linear interpolation from precomputed 65x4 Hann-Sinc LUT
        const float pos = f * lut_scale;
        uint32_t idx = static_cast<uint32_t>(pos);
        if (idx >= kKernelLutN) idx = kKernelLutN - 1u;
        const float frac = pos - static_cast<float>(idx);
        const float *k0 = kernel_lut[idx];
        const float *k1 = kernel_lut[idx + 1u];
        lut_w0[k] = k0[0] + (k1[0] - k0[0]) * frac;
        lut_w1[k] = k0[1] + (k1[1] - k0[1]) * frac;
        lut_w2[k] = k0[2] + (k1[2] - k0[2]) * frac;
        lut_w3[k] = k0[3] + (k1[3] - k0[3]) * frac;
    }
}

void DropDsp::init(float sample_rate)
{
    fs = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    bypass_fade_step = 1.0f / (0.003f * fs);

    // Total latency @48kHz = 30 (31-tap HB dec+int) + ((kM - 1) + pipe_delay_24k) * 2
    pipe_delay_24k = (kH >= 96u) ? 64u : (kH / 2u);  // 64 @24kHz for 3-callback pipeline (Stage0 @0, Stage1 @32, Stage2 @64)
    total_latency_48k = 30u + ((kM - 1u + pipe_delay_24k) * 2u);

    bypassed = false;
    drop_step = DROP_M3;
    clarity_pct = 65.0f;
    attack_pct = 80.0f;

    init_tables();
    rebuild_step_lut();
    reset();
}

void DropDsp::reset()
{
    bypass_fade = bypassed ? 0.0f : 1.0f;
    for (uint32_t i = 0u; i < kDryCap; ++i) dry_ring[i] = 0.0f;
    dry_wr = 0u;

    for (uint32_t i = 0u; i < kHbBuf; ++i) {
        dec_hist[i] = 0.0f;
        int_hist[i] = 0.0f;
    }
    dec_wr = 0u;
    dec_phase = 0u;
    int_wr = 0u;
    hpf_z1 = 0.0f;
    hpf_z2 = 0.0f;

    for (uint32_t i = 0u; i < kN; ++i) {
        in_ring[i] = 0.0f;
    }
    in_wr = 0u;

    for (uint32_t i = 0u; i < kOlaCap; ++i) ola_ring[i] = 0.0f;
    ola_rd = 0u;
    hop_cnt = 0u;
    pipe_stage = PIPE_IDLE;

    for (uint32_t k = 0u; k < kHalfN; ++k) {
        spec_buf_re[0][k] = 1.0f;
        spec_buf_im[0][k] = 0.0f;
        spec_buf_re[1][k] = 1.0f;
        spec_buf_im[1][k] = 0.0f;
        out_re[k] = 0.0f;
        out_im[k] = 0.0f;
        ifft_re[k] = 0.0f;
        ifft_im[k] = 0.0f;
    }
    for (uint32_t k = 0u; k <= kSpecMax + 1u; ++k) {
        mag_buf[0][k] = 0.0f;
        mag_buf[1][k] = 0.0f;
        synth_angle[k] = 0.0f;
    }
    for (uint32_t b = 0u; b < kFormantBands; ++b) {
        stage_env_in[b] = 0.0f;
        clarity_gain_sm[b] = 1.0f;
    }
    hist_idx = 0u;
    stage_n_peaks = 0u;
    stage_max_mag = 0.0f;
    stage_in_transient = false;
    stage_onset_trig = false;
    prev_hf_flux = 0.0f;
    prev_total_mag = 0.0f;
    transient_hold = 0u;
    onset_cooldown = 0u;
}

void DropDsp::set_param(uint32_t index, float value)
{
    switch (index) {
        case P_BYPASS:
            bypassed = (value >= 0.5f);
            break;
        case P_DROP_STEP: {
            int32_t st = static_cast<int32_t>(value + 0.5f);
            if (st < 0) st = 0;
            if (st >= static_cast<int32_t>(DROP_COUNT)) st = static_cast<int32_t>(DROP_COUNT) - 1;
            const uint32_t next_step = static_cast<uint32_t>(st);
            if (next_step != drop_step) {
                drop_step = next_step;
                rebuild_step_lut();
            }
            break;
        }
        case P_CLARITY:
            clarity_pct = clampf(value, 0.0f, 100.0f);
            break;
        case P_ATTACK:
            attack_pct = clampf(value, 0.0f, 100.0f);
            break;
        default:
            break;
    }
}

static inline void radix4_stage_inlined(float *re, float *im, uint32_t kHalfN, uint32_t kN,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse) __attribute__((always_inline));
static inline void radix4_stage_inlined(float *re, float *im, uint32_t kHalfN, uint32_t kN,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse)
{
    const uint32_t q = len >> 2u;
    const uint32_t tw_step = kN / len;
    const uint32_t n_mask = kN - 1u;
    for (uint32_t i = 0u; i < kHalfN; i += len) {
        uint32_t idx1 = 0u;
        for (uint32_t j = 0u; j < q; ++j) {
            const uint32_t idx2 = (idx1 << 1u) & n_mask;
            const uint32_t idx3 = (idx1 + idx2) & n_mask;
            const float w1r = twid_cos[idx1], w1i = inv_sign * twid_sin[idx1];
            const float w2r = twid_cos[idx2], w2i = inv_sign * twid_sin[idx2];
            const float w3r = twid_cos[idx3], w3i = inv_sign * twid_sin[idx3];

            const uint32_t p0 = i + j;
            const uint32_t p1 = p0 + q;
            const uint32_t p2 = p1 + q;
            const uint32_t p3 = p2 + q;

            const float x0r = re[p0], x0i = im[p0];
            const float x1r = re[p1] * w1r - im[p1] * w1i;
            const float x1i = re[p1] * w1i + im[p1] * w1r;
            const float x2r = re[p2] * w2r - im[p2] * w2i;
            const float x2i = re[p2] * w2i + im[p2] * w2r;
            const float x3r = re[p3] * w3r - im[p3] * w3i;
            const float x3i = re[p3] * w3i + im[p3] * w3r;

            const float t0r = x0r + x2r, t0i = x0i + x2i;
            const float t1r = x0r - x2r, t1i = x0i - x2i;
            const float t2r = x1r + x3r, t2i = x1i + x3i;
            const float t3r = x1r - x3r, t3i = x1i - x3i;

            const float j3r = inverse ? -t3i : t3i;
            const float j3i = inverse ? t3r : -t3r;

            re[p0] = t0r + t2r; im[p0] = t0i + t2i;
            re[p1] = t1r + j3r; im[p1] = t1i + j3i;
            re[p2] = t0r - t2r; im[p2] = t0i - t2i;
            re[p3] = t1r - j3r; im[p3] = t1i - j3i;

            idx1 += tw_step;
        }
    }
}

void DropDsp::fft_half(float *re, float *im, bool inverse, bool do_permute) const
{
    // In-place palindromic Radix-(4,4,2,4,4) permutation when caller didn't pre-permute
    if (do_permute) {
        for (uint32_t i = 0u; i < kHalfN; ++i) {
            const uint32_t j = bitrev[i];
            if (i < j) {
                const float tr = re[i]; re[i] = re[j]; re[j] = tr;
                const float ti = im[i]; im[i] = im[j]; im[j] = ti;
            }
        }
    }

    // Pass 1: Multiply-free Radix-4 (len = 4, q = 1)
    for (uint32_t i = 0u; i < kHalfN; i += 4u) {
        const float x0r = re[i],      x0i = im[i];
        const float x1r = re[i + 1u], x1i = im[i + 1u];
        const float x2r = re[i + 2u], x2i = im[i + 2u];
        const float x3r = re[i + 3u], x3i = im[i + 3u];
        const float t0r = x0r + x2r, t0i = x0i + x2i;
        const float t1r = x0r - x2r, t1i = x0i - x2i;
        const float t2r = x1r + x3r, t2i = x1i + x3i;
        const float t3r = x1r - x3r, t3i = x1i - x3i;
        const float j3r = inverse ? -t3i : t3i;
        const float j3i = inverse ? t3r : -t3r;
        re[i]      = t0r + t2r; im[i]      = t0i + t2i;
        re[i + 1u] = t1r + j3r; im[i + 1u] = t1i + j3i;
        re[i + 2u] = t0r - t2r; im[i + 2u] = t0i - t2i;
        re[i + 3u] = t1r - j3r; im[i + 3u] = t1i - j3i;
    }

    const float inv_sign = inverse ? 1.0f : -1.0f;

    // Pass 2: Radix-4 (len = 16)
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 16u, inv_sign, inverse);

    // Pass 3: Radix-2 (len = 32, q = 16)
    {
        const uint32_t tw_step = kN / 32u;
        for (uint32_t i = 0u; i < kHalfN; i += 32u) {
            uint32_t idx = 0u;
            for (uint32_t j = 0u; j < 16u; ++j) {
                const float wr = twid_cos[idx];
                const float wi = inv_sign * twid_sin[idx];
                const uint32_t p0 = i + j;
                const uint32_t p1 = p0 + 16u;
                const float ur = re[p0], ui = im[p0];
                const float vr = re[p1] * wr - im[p1] * wi;
                const float vi = re[p1] * wi + im[p1] * wr;
                re[p0] = ur + vr; im[p0] = ui + vi;
                re[p1] = ur - vr; im[p1] = ui - vi;
                idx += tw_step;
            }
        }
    }

    // Passes 4 & 5: Radix-4 (len = 128, 512)
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 128u, inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 512u, inv_sign, inverse);
}

void DropDsp::real_fft_fwd(const float *x_time, float *X_re, float *X_im, float &nyq_re) const
{
    for (uint32_t r = 0u; r < kHalfN; ++r) {
        const uint32_t br = bitrev[r];
        X_re[r] = x_time[2u * br];
        X_im[r] = x_time[2u * br + 1u];
    }
    fft_half(X_re, X_im, false, false);

    const float z0r = X_re[0];
    const float z0i = X_im[0];
    X_re[0] = z0r + z0i;
    X_im[0] = 0.0f;
    nyq_re = z0r - z0i;

    const uint32_t mid = kHalfN >> 1u;
    X_im[mid] = -X_im[mid];

    for (uint32_t k = 1u; k < mid; ++k) {
        const uint32_t nk = kHalfN - k;
        const float ar = X_re[k], ai = X_im[k];
        const float br = X_re[nk], bi = -X_im[nk];
        const float er = 0.5f * (ar + br);
        const float ei = 0.5f * (ai + bi);
        const float or_ = 0.5f * (ai - bi);
        const float oi  = 0.5f * (br - ar);

        const float wc = twid_cos[k];
        const float ws_ = -twid_sin[k];
        const float tr = wc * or_ - ws_ * oi;
        const float ti = wc * oi  + ws_ * or_;

        X_re[k]  = er + tr;
        X_im[k]  = ei + ti;
        X_re[nk] = er - tr;
        X_im[nk] = -ei + ti;
    }
}

void DropDsp::real_fft_inv(const float *Y_re, const float *Y_im, float nyq_re,
                           float *zre, float *zim) const
{
    zre[0] = 0.5f * (Y_re[0] + nyq_re);  // bitrev[0] == 0
    zim[0] = 0.5f * (Y_re[0] - nyq_re);

    const uint32_t mid = kHalfN >> 1u;
    const uint32_t b_mid = bitrev[mid];
    zre[b_mid] = Y_re[mid];
    zim[b_mid] = -Y_im[mid];

    for (uint32_t k = 1u; k < mid; ++k) {
        const uint32_t nk = kHalfN - k;
        const float ykr = Y_re[k], yki = Y_im[k];
        const float ynr = Y_re[nk], yni = -Y_im[nk];

        const float er = 0.5f * (ykr + ynr);
        const float ei = 0.5f * (yki + yni);
        const float dr = 0.5f * (ykr - ynr);
        const float di = 0.5f * (yki - yni);

        const float wc = twid_cos[k];
        const float ws_ = twid_sin[k];
        const float or_ = wc * dr - ws_ * di;
        const float oi  = wc * di + ws_ * dr;

        const uint32_t bk = bitrev[k];
        const uint32_t bnk = bitrev[nk];
        zre[bk]  = er - oi;
        zim[bk]  = ei + or_;
        zre[bnk] = er + oi;
        zim[bnk] = -ei + or_;
    }

    fft_half(zre, zim, true, false);
}

void DropDsp::run_stage0_fwd()
{
    const uint32_t half_m = kM / 2u;
    const uint32_t nc = kN - half_m;
    const uint32_t mask = kN - 1u;

    // Flip double-buffer index cleanly: cur gets new frame, prv stays intact as previous hop without memcpy
    hist_idx ^= 1u;
    const uint32_t cur = hist_idx;
    const uint32_t prv = hist_idx ^ 1u;
    float *spec_re = spec_buf_re[cur];
    float *spec_im = spec_buf_im[cur];
    const float *prev_spec_re = spec_buf_re[prv];
    const float *prev_spec_im = spec_buf_im[prv];
    float *mag = mag_buf[cur];
    const float *prev_mag = mag_buf[prv];

    // Directly load windowed input into bit-reversed complex FFT buffer
    for (uint32_t r = 0u; r < kHalfN; ++r) {
        const uint32_t br2 = 2u * bitrev[r];
        const uint32_t n0 = (br2 + nc) & mask;
        const uint32_t n1 = (n0 + 1u) & mask;
        spec_re[r] = in_ring[(in_wr + n0) & mask] * wa[n0];
        spec_im[r] = in_ring[(in_wr + n1) & mask] * wa[n1];
    }

    fft_half(spec_re, spec_im, false, false);

    // Unpack real FFT spectrum in place
    const float z0r = spec_re[0];
    const float z0i = spec_im[0];
    spec_re[0] = z0r + z0i;
    spec_im[0] = 0.0f;

    const uint32_t mid = kHalfN >> 1u;
    spec_im[mid] = -spec_im[mid];

    for (uint32_t k = 1u; k < mid; ++k) {
        const uint32_t nk = kHalfN - k;
        const float ar = spec_re[k], ai = spec_im[k];
        const float br = spec_re[nk], bi = -spec_im[nk];
        const float er = 0.5f * (ar + br);
        const float ei = 0.5f * (ai + bi);
        const float or_ = 0.5f * (ai - bi);
        const float oi  = 0.5f * (br - ar);

        const float wc = twid_cos[k];
        const float ws_ = -twid_sin[k];
        const float tr = wc * or_ - ws_ * oi;
        const float ti = wc * oi  + ws_ * or_;

        spec_re[k]  = er + tr;
        spec_im[k]  = ei + ti;
        spec_re[nk] = er - tr;
        spec_im[nk] = -ei + ti;
    }

#if ITG_DROP_BENCH_PASSTHROUGH
    for (uint32_t k = 0u; k < kHalfN; ++k) {
        out_re[k] = spec_re[k];
        out_im[k] = spec_im[k];
    }
    return;
#endif

    // Magnitudes + High-band Spectral Flux + Peak detection
    const uint32_t k_lim = kSpecMax;
    const float attack = attack_pct * 0.01f;
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    float max_mag = 0.0f;
    float hf_flux = 0.0f;
    float hf_mag_sum = 0.0f;
    float total_mag = 0.0f;

    mag[0] = 0.0f;
    mag[1] = 0.0f;
    for (uint32_t k = 2u; k <= k_lim + 1u; ++k) {
        const float m = fast_hypot_l1(spec_re[k], spec_im[k]);
        mag[k] = m;
        total_mag += m;
        if (m > max_mag) max_mag = m;
        if (k >= 32u) {
            hf_mag_sum += m;
            const float diff = m - prev_mag[k];
            if (diff > 0.0f) hf_flux += diff;
        }
    }

    // Strict transient detector: requires BOTH high-band flux burst AND genuine envelope rise (never fires in sustain/decay)
    bool onset_trig = false;
    if (onset_cooldown > 0u) --onset_cooldown;
    if (attack > 0.01f && onset_cooldown == 0u &&
        total_mag > prev_total_mag * 1.12f &&
        hf_flux > 2.60f * prev_hf_flux && hf_flux > 0.25f * hf_mag_sum &&
        hf_flux > 1.50f && max_mag > 0.25f) {
        onset_trig = true;
        transient_hold = 3u;
        onset_cooldown = 18u;  // ~48 ms refractory holdoff prevents sustain/vibrato chopping
    }
    prev_hf_flux += (hf_flux - prev_hf_flux) * 0.22f;
    prev_total_mag += (total_mag - prev_total_mag) * 0.35f;
    stage_onset_trig = onset_trig;
    stage_in_transient = (transient_hold > 0u);
    if (transient_hold > 0u) --transient_hold;

    // Collect genuine spectral partials down to -50 dB relative (eliminates noise-ripple peak churn;
    // surrounding bins down to -120 dB remain mapped inside each peak's ROI so zero skirts are lost)
    uint32_t n_peaks = 0u;
    const float rel_floor = max_mag * 3e-3f;
    const float peak_floor = (rel_floor > 2e-3f) ? rel_floor : 2e-3f;
    for (uint32_t k = 2u; k < k_lim; ++k) {
        const float m = mag[k];
        if (m > peak_floor && m >= mag[k - 1u] && m >= mag[k + 1u]) {
            if (n_peaks < kMaxPeaks) {
                stage_peaks[n_peaks++] = static_cast<uint16_t>(k);
            }
        }
    }
    stage_n_peaks = n_peaks;
    stage_max_mag = max_mag;

    // Precompute input Clarity envelope + ROI valley bounds + peak phase-locking rotation in Stage 0
    if (clarity_pct > 1.0f && max_mag > 1e-4f) {
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            const uint32_t b0 = kClarityEdges[b];
            const uint32_t b1 = kClarityEdges[b + 1u];
            float sum = 0.0f;
            for (uint32_t k = b0; k < b1; ++k) sum += mag[k];
            stage_env_in[b] = sum * kClarityInvLen[b];
        }
    }

    if (n_peaks > 0u && max_mag > 1e-4f) {
        const float nom_scale = kTwoPi * static_cast<float>(kH) / static_cast<float>(kN);
        uint32_t prev_b_end = 2u;
        float next_ang_tmp[kMaxPeaks];
        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = stage_peaks[pi];
            uint32_t b_end = k_lim;
            if (pi + 1u < n_peaks) {
                const uint32_t p_next = stage_peaks[pi + 1u];
                uint32_t vmin_idx = (p + p_next) >> 1u;
                float vmin = mag[vmin_idx];
                for (uint32_t r = p + 1u; r < p_next; ++r) {
                    if (mag[r] < vmin) {
                        vmin = mag[r];
                        vmin_idx = r;
                    }
                }
                b_end = vmin_idx + 1u;
            }
            // When neighboring harmonics/notes sit closely (<= 7 bins), exclude heavily mixed valley midpoint
            // bins outside [p-1..p+1] from rigid cross-modulation so sustain stays pure and beat-free
            uint32_t roi_s = prev_b_end;
            uint32_t roi_e = b_end;
            prev_b_end = b_end;
            if (pi > 0u && (p - stage_peaks[pi - 1u]) <= 7u && p > 1u && roi_s < p - 1u) {
                roi_s = p - 1u;
            }
            if (pi + 1u < n_peaks && (stage_peaks[pi + 1u] - p) <= 7u && roi_e > p + 2u) {
                roi_e = p + 2u;
            }
            stage_roi_start[pi] = static_cast<uint16_t>(roi_s);
            stage_roi_end[pi] = static_cast<uint16_t>(roi_e);

            const float cur_re = spec_re[p];
            const float cur_im = spec_im[p];
            const float inv_mp = fast_inv_sqrtf(cur_re * cur_re + cur_im * cur_im + 1e-18f);
            const float ur = cur_re * inv_mp;
            const float ui = cur_im * inv_mp;

            uint32_t anc = p;
            if (prev_mag[p - 1u] > prev_mag[anc]) anc = p - 1u;
            if (prev_mag[p + 1u] > prev_mag[anc]) anc = p + 1u;

            const float pr = prev_spec_re[anc];
            const float pii = prev_spec_im[anc];
            const float zr = cur_re * pr + cur_im * pii;
            const float zi = cur_im * pr - cur_re * pii;

            const float nom_p = static_cast<float>(p) * nom_scale;
            const float dphi = fast_atan2f(zi, zr);
            const float dev = wrap_pi(dphi - nom_p);
            const float true_adv = nom_p + dev;

            float psi = wrap_pi(synth_angle[anc] + alpha * true_adv);
            if (onset_trig && p >= 44u && attack > 0.01f) {
                const float raw_ang = fast_atan2f(ui, ur);
                const float delta_sync = wrap_pi(raw_ang - psi);
                psi = wrap_pi(psi + attack * delta_sync);
            }
            next_ang_tmp[pi] = psi;

            float tc = 1.0f, ts = 0.0f;
            lut_sincos(psi, twid_cos, twid_sin, kN - 1u, tc, ts);
            stage_rot_re[pi] = tc * ur + ts * ui;
            stage_rot_im[pi] = ts * ur - tc * ui;
        }
        // Keep continuous phase propagation across peak neighborhoods [p-1..p+1] so minor bin shifts never snap to 0
        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = stage_peaks[pi];
            const float psi = next_ang_tmp[pi];
            synth_angle[p] = psi;
            if (p > 2u && (pi == 0u || stage_peaks[pi - 1u] + 1u < p)) synth_angle[p - 1u] = psi;
            if (p + 1u < k_lim && (pi + 1u >= n_peaks || stage_peaks[pi + 1u] > p + 1u)) synth_angle[p + 1u] = psi;
        }
    } else {
        for (uint32_t k = 0u; k <= k_lim + 1u; ++k) synth_angle[k] = 0.0f;
    }
}

void DropDsp::run_stage1_shift()
{
#if ITG_DROP_BENCH_PASSTHROUGH
    return;
#endif
    const uint32_t k_lim = kSpecMax;
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float clarity = clarity_pct * 0.01f;
    const float attack = attack_pct * 0.01f;
    const float max_mag = stage_max_mag;
    const uint32_t n_peaks = stage_n_peaks;
    const float *spec_re = spec_buf_re[hist_idx];
    const float *spec_im = spec_buf_im[hist_idx];

    // Max reachable output bin is floor(k_lim * 0.943874) + 2 <= 418 < 448 (upper bins stay 0)
    for (uint32_t k = 0u; k < 448u; ++k) {
        out_re[k] = 0.0f;
        out_im[k] = 0.0f;
    }

    // ROI coherent rotation & branchless 4-point Hann-Sinc LUT scatter
    if (n_peaks > 0u && max_mag > 1e-4f) {
        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t b_start = stage_roi_start[pi];
            const uint32_t b_end = stage_roi_end[pi];
            const float rot_re = stage_rot_re[pi];
            const float rot_im = stage_rot_im[pi];

            for (uint32_t k = b_start; k < b_end; ++k) {
                const float xkr = spec_re[k];
                const float xki = spec_im[k];
                const float yr = xkr * rot_re - xki * rot_im;
                const float yi = xkr * rot_im + xki * rot_re;

                const int32_t m0 = lut_m0[k];
                const float w0 = lut_w0[k], w1 = lut_w1[k], w2 = lut_w2[k], w3 = lut_w3[k];

                out_re[m0 - 1] += yr * w0; out_im[m0 - 1] += yi * w0;
                out_re[m0]     += yr * w1; out_im[m0]     += yi * w1;
                out_re[m0 + 1] += yr * w2; out_im[m0 + 1] += yi * w2;
                out_re[m0 + 2] += yr * w3; out_im[m0 + 2] += yi * w3;
            }
        }
    }

    // Band-limited CLARITY (120 Hz .. 6.5 kHz ONLY; temporally smoothed to prevent 375 Hz gain pumping)
    if (clarity > 0.01f && max_mag > 1e-4f) {
        float env_out_raw[kFormantBands];
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            const uint32_t b0 = kClarityEdges[b];
            const uint32_t b1 = kClarityEdges[b + 1u];
            float osum = 0.0f;
            for (uint32_t k = b0; k < b1; ++k) osum += fast_hypot_l1(out_re[k], out_im[k]);
            env_out_raw[b] = osum * kClarityInvLen[b];
        }
        const float shift_depth = clampf((1.0f - alpha) * 2.0f, 0.0f, 1.0f);
        const float noise_gate = max_mag * 0.015f + 1e-4f;
        const float gamma_base = clarity * 0.80f;
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            const float im1 = stage_env_in[b > 0u ? (b - 1u) : 0u];
            const float ip1 = stage_env_in[(b + 1u < kFormantBands) ? (b + 1u) : (kFormantBands - 1u)];
            const float e_in = 0.25f * im1 + 0.50f * stage_env_in[b] + 0.25f * ip1;
            const float om1 = env_out_raw[b > 0u ? (b - 1u) : 0u];
            const float op1 = env_out_raw[(b + 1u < kFormantBands) ? (b + 1u) : (kFormantBands - 1u)];
            const float e_out = 0.25f * om1 + 0.50f * env_out_raw[b] + 0.25f * op1;

            // Gentle low-end taper (120..330 Hz) keeps shifted fundamentals solid without valley boost
            float band_weight = 1.0f;
            if (b < 4u) band_weight = 0.35f + 0.18f * static_cast<float>(b);

            float gain = 1.0f;
            if (e_in > noise_gate && e_out > noise_gate) {
                float ratio = (e_in + noise_gate) / (e_out + noise_gate);
                ratio = clampf(ratio, 0.50f, 2.00f);
                gain = 1.0f + (gamma_base * band_weight) * (ratio - 1.0f);
            }
            if (b >= 8u && b <= 15u) {
                gain *= (1.0f + clarity * shift_depth * 0.28f);
            }
            gain = clampf(gain, 0.50f, 2.20f);
            clarity_gain_sm[b] += (gain - clarity_gain_sm[b]) * 0.16f;
            const float g_apply = clarity_gain_sm[b];

            const uint32_t b0 = kClarityEdges[b];
            const uint32_t b1 = kClarityEdges[b + 1u];
            for (uint32_t k = b0; k < b1; ++k) {
                out_re[k] *= g_apply;
                out_im[k] *= g_apply;
            }
        }
    }

    // ATTACK HF unpitched transient attack preserve (~8 ms window on genuine onset only)
    if (stage_in_transient && attack > 0.01f) {
        const float hf_blend = attack * 0.16f;
        for (uint32_t k = 128u; k < k_lim; ++k) {
            out_re[k] += spec_re[k] * hf_blend;
            out_im[k] += spec_im[k] * hf_blend;
        }
    }

    // Enforce Bin 0 & Bin 1 strict zero clamp
    out_re[0] = 0.0f; out_im[0] = 0.0f;
    out_re[1] = 0.0f; out_im[1] = 0.0f;
}

void DropDsp::run_stage2_inv(uint32_t ola_lead)
{
    const uint32_t half_m = kM / 2u;
    const uint32_t mask = kN - 1u;
    const uint32_t ola_mask = kOlaCap - 1u;

    real_fft_inv(out_re, out_im, 0.0f, ifft_re, ifft_im);

    // ws[m] already pre-scaled by 1/kHalfN; read directly from interleaved (ifft_re, ifft_im)
    for (uint32_t m = 0u; m < kM; ++m) {
        const uint32_t t = (m + kN - half_m) & mask;
        const float samp = (t & 1u) ? ifft_im[t >> 1u] : ifft_re[t >> 1u];
        const uint32_t dst = (ola_rd + ola_lead + m) & ola_mask;
        ola_ring[dst] += samp * ws[m];
    }
}

void DropDsp::process(const float *in, float *out, uint32_t frames)
{
    const uint32_t hb_mask = kHbBuf - 1u;
    const uint32_t in_mask = kN - 1u;
    const uint32_t ola_mask = kOlaCap - 1u;
    const uint32_t dry_mask = kDryCap - 1u;
    const uint32_t dry_comp_delay = total_latency_48k;
    const bool mix_dry = (drop_step == DROP_OD);
    const bool small_cb = (frames <= 40u);

    // For small callbacks (e.g., 32 frames @48kHz), execute at most 1 queued stage at callback entry
    if (small_cb && pipe_stage != PIPE_IDLE) {
        if (pipe_stage == PIPE_WAIT_SHIFT) {
            run_stage1_shift();
            pipe_stage = PIPE_WAIT_INV;
        } else if (pipe_stage == PIPE_WAIT_INV) {
            const uint32_t lead = (hop_cnt < pipe_delay_24k) ? (pipe_delay_24k - 1u - hop_cnt) : 0u;
            run_stage2_inv(lead);
            pipe_stage = PIPE_IDLE;
        }
    }

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || resona_fabsf(x) > 1e6f) x = 0.0f;

        dry_ring[dry_wr] = x;
        const float x_delayed = dry_ring[(dry_wr + kDryCap - dry_comp_delay) & dry_mask];
        dry_wr = (dry_wr + 1u) & dry_mask;

        const float bp_tgt = bypassed ? 0.0f : 1.0f;
        if (bypass_fade < bp_tgt) {
            bypass_fade += bypass_fade_step;
            if (bypass_fade > bp_tgt) bypass_fade = bp_tgt;
        } else if (bypass_fade > bp_tgt) {
            bypass_fade -= bypass_fade_step;
            if (bypass_fade < bp_tgt) bypass_fade = bp_tgt;
        }

        dec_hist[dec_wr] = x;
        float wet_48k = 0.0f;

        if (dec_phase == 0u) {
            // 1) 31-tap linear-phase Half-band Decimation (48kHz -> 24kHz)
            float y24 = 0.5f * dec_hist[(dec_wr + kHbBuf - 15u) & hb_mask];
            y24 += hb_odd[0] * (dec_hist[(dec_wr + kHbBuf - 14u) & hb_mask] + dec_hist[(dec_wr + kHbBuf - 16u) & hb_mask]);
            y24 += hb_odd[1] * (dec_hist[(dec_wr + kHbBuf - 12u) & hb_mask] + dec_hist[(dec_wr + kHbBuf - 18u) & hb_mask]);
            y24 += hb_odd[2] * (dec_hist[(dec_wr + kHbBuf - 10u) & hb_mask] + dec_hist[(dec_wr + kHbBuf - 20u) & hb_mask]);
            y24 += hb_odd[3] * (dec_hist[(dec_wr + kHbBuf - 8u)  & hb_mask] + dec_hist[(dec_wr + kHbBuf - 22u) & hb_mask]);
            y24 += hb_odd[4] * (dec_hist[(dec_wr + kHbBuf - 6u)  & hb_mask] + dec_hist[(dec_wr + kHbBuf - 24u) & hb_mask]);
            y24 += hb_odd[5] * (dec_hist[(dec_wr + kHbBuf - 4u)  & hb_mask] + dec_hist[(dec_wr + kHbBuf - 26u) & hb_mask]);
            y24 += hb_odd[6] * (dec_hist[(dec_wr + kHbBuf - 2u)  & hb_mask] + dec_hist[(dec_wr + kHbBuf - 28u) & hb_mask]);
            y24 += hb_odd[7] * (dec_hist[(dec_wr + kHbBuf - 0u)  & hb_mask] + dec_hist[(dec_wr + kHbBuf - 30u) & hb_mask]);

            // Req 3: 35 Hz 2nd-order Butterworth HPF (24 kHz domain, TDF-II)
            const float y_hp = hpf_b0 * y24 + hpf_z1;
            const float z1n = hpf_b1 * y24 - hpf_a1 * y_hp + hpf_z2;
            const float z2n = hpf_b2 * y24 - hpf_a2 * y_hp;
            hpf_z1 = (resona_fabsf(z1n) < 1e-20f) ? 0.0f : z1n;
            hpf_z2 = (resona_fabsf(z2n) < 1e-20f) ? 0.0f : z2n;

            in_ring[in_wr] = y_hp;
            in_wr = (in_wr + 1u) & in_mask;
            ++hop_cnt;

            // Pipelined STFT Scheduler:
            //   If kH >= 96 (3 callbacks/hop): Stage 0 @ hop=0, Stage 1 @ hop=32, Stage 2 @ hop=64
            //   If kH <= 64 (2 callbacks/hop): Stage 0 @ hop=0, Stage 1+2 @ hop=pipe_delay_24k
            if (kH >= 96u) {
                if (hop_cnt == 32u) {
                    if (pipe_stage == PIPE_WAIT_SHIFT) {
                        run_stage1_shift();
                        pipe_stage = PIPE_WAIT_INV;
                    }
                } else if (hop_cnt == 64u) {
                    if (pipe_stage == PIPE_WAIT_SHIFT) {
                        run_stage1_shift();
                        pipe_stage = PIPE_WAIT_INV;
                    }
                    if (pipe_stage == PIPE_WAIT_INV) {
                        run_stage2_inv(0u);
                        pipe_stage = PIPE_IDLE;
                    }
                } else if (hop_cnt >= kH) {
                    hop_cnt = 0u;
                    if (pipe_stage == PIPE_WAIT_SHIFT) {
                        run_stage1_shift();
                        pipe_stage = PIPE_WAIT_INV;
                    }
                    if (pipe_stage == PIPE_WAIT_INV) {
                        run_stage2_inv(0u);
                        pipe_stage = PIPE_IDLE;
                    }
                    run_stage0_fwd();
                    pipe_stage = PIPE_WAIT_SHIFT;
                }
            } else if (hop_cnt == pipe_delay_24k) {
                if (pipe_stage == PIPE_WAIT_SHIFT) {
                    run_stage1_shift();
                    pipe_stage = PIPE_WAIT_INV;
                }
                if (pipe_stage == PIPE_WAIT_INV) {
                    run_stage2_inv(0u);
                    pipe_stage = PIPE_IDLE;
                }
            } else if (hop_cnt >= kH) {
                hop_cnt = 0u;
                if (pipe_stage == PIPE_WAIT_SHIFT) {
                    run_stage1_shift();
                    pipe_stage = PIPE_WAIT_INV;
                }
                if (pipe_stage == PIPE_WAIT_INV) {
                    run_stage2_inv(0u);
                    pipe_stage = PIPE_IDLE;
                }
                run_stage0_fwd();
                pipe_stage = PIPE_WAIT_SHIFT;
            }

            const float out24 = ola_ring[ola_rd];
            ola_ring[ola_rd] = 0.0f;
            ola_rd = (ola_rd + 1u) & ola_mask;

            // 2) 31-tap linear-phase Half-band Interpolation (phase 0 hits odd-dist offsets 14,16..0,30)
            int_hist[int_wr] = 2.0f * out24;
            wet_48k  = hb_odd[0] * (int_hist[(int_wr + kHbBuf - 14u) & hb_mask] + int_hist[(int_wr + kHbBuf - 16u) & hb_mask]);
            wet_48k += hb_odd[1] * (int_hist[(int_wr + kHbBuf - 12u) & hb_mask] + int_hist[(int_wr + kHbBuf - 18u) & hb_mask]);
            wet_48k += hb_odd[2] * (int_hist[(int_wr + kHbBuf - 10u) & hb_mask] + int_hist[(int_wr + kHbBuf - 20u) & hb_mask]);
            wet_48k += hb_odd[3] * (int_hist[(int_wr + kHbBuf - 8u)  & hb_mask] + int_hist[(int_wr + kHbBuf - 22u) & hb_mask]);
            wet_48k += hb_odd[4] * (int_hist[(int_wr + kHbBuf - 6u)  & hb_mask] + int_hist[(int_wr + kHbBuf - 24u) & hb_mask]);
            wet_48k += hb_odd[5] * (int_hist[(int_wr + kHbBuf - 4u)  & hb_mask] + int_hist[(int_wr + kHbBuf - 26u) & hb_mask]);
            wet_48k += hb_odd[6] * (int_hist[(int_wr + kHbBuf - 2u)  & hb_mask] + int_hist[(int_wr + kHbBuf - 28u) & hb_mask]);
            wet_48k += hb_odd[7] * (int_hist[(int_wr + kHbBuf - 0u)  & hb_mask] + int_hist[(int_wr + kHbBuf - 30u) & hb_mask]);
        } else {
            int_hist[int_wr] = 0.0f;
            wet_48k = 0.5f * int_hist[(int_wr + kHbBuf - 15u) & hb_mask];
        }

        dec_wr = (dec_wr + 1u) & hb_mask;
        int_wr = (int_wr + 1u) & hb_mask;
        dec_phase ^= 1u;

        const float active_out = mix_dry ? (0.58f * x_delayed + 0.68f * wet_48k) : wet_48k;
        float y = x * (1.0f - bypass_fade) + active_out * bypass_fade;
        if (!(y == y) || resona_fabsf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}
