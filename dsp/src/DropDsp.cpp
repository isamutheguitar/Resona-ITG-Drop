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
// DropDsp.cpp: v0.6.0 48kHz Native Hybrid MR-STFT Polyphonic Drop Shifter.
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

// 32 Bark-scaled perceptual bands covering ~70 Hz (bin 3) to ~15.5 kHz (bin 660) @ 48kHz / N=2048
constexpr uint16_t kClarityEdges[DropDsp::kFormantBands + 1u] = {
    3,   5,   7,   9,   12,  15,  18,  22,  26,  31,  37,  44,
    52,  61,  72,  84,  98,  114, 132, 152, 174, 198, 224, 252,
    284, 318, 356, 398, 444, 494, 546, 600, 660
};

// Band geometric centers in bin space (monotonic for smooth per-bin linear interpolation)
constexpr uint16_t kClarityCenters[DropDsp::kFormantBands] = {
    4,   6,   8,   10,  13,  16,  20,  24,  28,  34,  40,  48,
    56,  66,  78,  91,  106, 123, 142, 163, 186, 211, 238, 268,
    301, 337, 377, 421, 469, 520, 573, 630
};

static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c, uint32_t tw_n,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse) __attribute__((always_inline));
static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c, uint32_t tw_n,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse)
{
    const uint32_t q = len >> 2u;
    const uint32_t tw_step = tw_n / len;
    const uint32_t n_mask = tw_n - 1u;
    for (uint32_t i = 0u; i < len_c; i += len) {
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

static inline void smooth_band_env(float *env, uint32_t n)
{
    float tmp[DropDsp::kFormantBands];
    for (int pass = 0; pass < 2; ++pass) {
        for (uint32_t b = 0u; b < n; ++b) {
            const float xm1 = env[b > 0u ? (b - 1u) : 0u];
            const float xp1 = env[(b + 1u < n) ? (b + 1u) : (n - 1u)];
            tmp[b] = 0.25f * xm1 + 0.50f * env[b] + 0.25f * xp1;
        }
        for (uint32_t b = 0u; b < n; ++b) env[b] = tmp[b];
    }
}

}  // namespace

void DropDsp::init_tables()
{
    // 1) 48 kHz 35 Hz 2nd-order Butterworth HPF
    {
        const float w0 = kTwoPi * 35.0f / fs;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float alpha_q = sn / (2.0f * 0.70710678f);
        const float a0_inv = 1.0f / (1.0f + alpha_q);
        hpf_b0 = (0.5f * (1.0f + cs)) * a0_inv;
        hpf_b1 = -(1.0f + cs) * a0_inv;
        hpf_b2 = hpf_b0;
        hpf_a1 = (-2.0f * cs) * a0_inv;
        hpf_a2 = (1.0f - alpha_q) * a0_inv;
    }

    // 2) Parallel MR anti-aliasing LPF (48 kHz -> 12 kHz guide, fc = 4800 Hz 2nd-order Butterworth)
    {
        const float w0 = kTwoPi * 4800.0f / fs;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float alpha_q = sn / (2.0f * 0.70710678f);
        const float a0_inv = 1.0f / (1.0f + alpha_q);
        lo_lpf_b0 = (0.5f * (1.0f - cs)) * a0_inv;
        lo_lpf_b1 = (1.0f - cs) * a0_inv;
        lo_lpf_b2 = lo_lpf_b0;
        lo_lpf_a1 = (-2.0f * cs) * a0_inv;
        lo_lpf_a2 = (1.0f - alpha_q) * a0_inv;
    }

    // 3) Full [0, 2*pi) cosine/sine LUT of length kN = 2048
    for (uint32_t k = 0u; k < kN; ++k) {
        const float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(kN);
        twid_cos[k] = resona_cosf(ang);
        twid_sin[k] = resona_sinf(ang);
    }

    // 4) Palindromic Radix-4^5 bit-reversal for kHalfN = 1024 (exact involution)
    for (uint32_t i = 0u; i < kHalfN; ++i) {
        uint32_t r = ((i >> 0u) & 3u) << 8u;
        r |= ((i >> 2u) & 3u) << 6u;
        r |= ((i >> 4u) & 3u) << 4u;
        r |= ((i >> 6u) & 3u) << 2u;
        r |= ((i >> 8u) & 3u);
        bitrev[i] = static_cast<uint16_t>(r);
    }

    // 5) Palindromic Radix-(4,4,2,4,4) permutation for kLoHalfN = 512 (exact involution)
    for (uint32_t i = 0u; i < kLoHalfN; ++i) {
        uint32_t r = (i & 3u) << 7u;
        r |= ((i >> 2u) & 3u) << 5u;
        r |= (i & 16u);
        r |= ((i >> 5u) & 3u) << 2u;
        r |= ((i >> 7u) & 3u);
        lo_bitrev[i] = static_cast<uint16_t>(r);
    }

    // 6) Asymmetric 48 kHz Analysis window wa[0..2047] peaking at synthesis center nc = kN - kM/2 (256)
    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t nc = kN - kWaTail;
    for (uint32_t n = 0u; n < kN; ++n) {
        if (n < nc) {
            const float u = static_cast<float>(n) / static_cast<float>(nc);
            wa[n] = 0.5f * (1.0f - resona_cosf(kPi * u));
        } else {
            const float u = static_cast<float>(n - nc) / static_cast<float>(kWaTail);
            wa[n] = 0.5f * (1.0f + resona_cosf(kPi * u));
        }
    }

    // 7) Right-aligned Hann synthesis window ws[0..kM-1] with exact per-phase COLA normalization for kH = 128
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
    const float inv_halfn = 1.0f / static_cast<float>(kHalfN);
    for (uint32_t m = 0u; m < kM; ++m) {
        const float s = colasum[m % kH];
        if (s > 1e-6f) ws[m] = (ws[m] / s) * inv_halfn;
    }

    // 8) Low-band MR guide Hann window lo_wa[0..1023]
    for (uint32_t n = 0u; n < kLoN; ++n) {
        const float u = static_cast<float>(n) / static_cast<float>(kLoN);
        lo_wa[n] = 0.5f * (1.0f - resona_cosf(kTwoPi * u));
    }

    // 9) 8-point Blackman-Windowed Sinc LUT (129 x 8 entries; <= -70 dB sidelobe leakage)
    for (uint32_t fi = 0u; fi <= kKernelLutN; ++fi) {
        const float f = static_cast<float>(fi) / static_cast<float>(kKernelLutN);
        float w[8];
        float wsum = 0.0f;
        for (int32_t j = 0; j < 8; ++j) {
            const float d = static_cast<float>(j - 3) - f;  // -3..+4 relative to m0
            const float ad = absf(d);
            float kw = 0.0f;
            if (ad < 1e-5f) {
                kw = 1.0f;
            } else if (ad < 4.0f) {
                const float win = 0.42f + 0.50f * resona_cosf(kPi * d * 0.25f) + 0.08f * resona_cosf(kPi * d * 0.50f);
                kw = (resona_sinf(kPi * d) / (kPi * d)) * win;
            }
            w[j] = kw;
            wsum += kw;
        }
        const float inv_sum = (wsum > 1e-6f) ? (1.0f / wsum) : 1.0f;
        for (int32_t j = 0; j < 8; ++j) {
            kernel_lut[fi][j] = w[j] * inv_sum;
        }
    }
}

void DropDsp::rebuild_step_lut()
{
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float lut_scale = static_cast<float>(kKernelLutN);

    for (uint32_t k = 0u; k <= kSpecMax + 2u; ++k) {
        const float kf = static_cast<float>(k) * alpha;
        const int32_t m0 = static_cast<int32_t>(kf);
        const float f = kf - static_cast<float>(m0);
        uint32_t idx = static_cast<uint32_t>(f * lut_scale + 0.5f);
        if (idx > kKernelLutN) idx = kKernelLutN;
        lut_bin[k].m0 = static_cast<int16_t>(m0);
        lut_bin[k].kidx = static_cast<uint16_t>(idx);
    }
}

void DropDsp::init(float sample_rate)
{
    fs = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    bypass_fade_step = 1.0f / (0.003f * fs);

    // 48 kHz Native 2-stage pipeline (H=128, M=512): latency = (kM - 1) + (kH / 2) = 575 samples (11.98 ms)
    total_latency_48k = (kM - 1u) + (kH / 2u);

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

    hpf_z1 = 0.0f;
    hpf_z2 = 0.0f;
    lo_lpf_z1 = 0.0f;
    lo_lpf_z2 = 0.0f;
    decim4_cnt = 0u;

    for (uint32_t i = 0u; i < kN; ++i) in_ring[i] = 0.0f;
    in_wr = 0u;
    for (uint32_t i = 0u; i < kOlaCap; ++i) ola_ring[i] = 0.0f;
    ola_rd = 0u;
    hop_cnt = 0u;

    for (uint32_t k = 0u; k < kHalfN; ++k) {
        out_re[k] = 0.0f; out_im[k] = 0.0f;
    }
    for (uint32_t k = 0u; k < kOutZeroLen; ++k) {
        spec_buf_re[0][k] = 1.0f; spec_buf_im[0][k] = 0.0f;
        spec_buf_re[1][k] = 1.0f; spec_buf_im[1][k] = 0.0f;
    }
    for (uint32_t k = 0u; k <= kSpecMax + 3u; ++k) {
        mag_buf[0][k] = 0.0f;
        mag_buf[1][k] = 0.0f;
        synth_angle[k] = 0.0f;
    }
    for (uint32_t b = 0u; b < kFormantBands; ++b) clarity_gain_sm[b] = 1.0f;
    hist_idx = 0u;
    prev_hf_flux = 0.0f;
    prev_total_mag = 0.0f;
    transient_hold = 0u;
    onset_cooldown = 0u;
    stage_max_mag = 0.0f;
    stage_attack = 0.0f;
    stage_in_transient = false;
    stage_klim = kSpecMax;
    stage_n_peaks = 0u;

    for (uint32_t i = 0u; i < kLoN; ++i) lo_ring[i] = 0.0f;
    lo_wr = 0u;
    for (uint32_t k = 0u; k < kLoHalfN; ++k) {
        lo_fft_re[k] = 0.0f;
        lo_fft_im[k] = 0.0f;
    }
    for (uint32_t k = 0u; k <= kLoSpecMax + 3u; ++k) lo_mag[k] = 0.0f;
    for (uint32_t k = 0u; k < kLoMaxPeaks; ++k) {
        lo_peak_k48[k] = 0.0f;
        lo_peak_amp[k] = 0.0f;
    }
    lo_n_peaks = 0u;
    lo_sched_phase = 0u;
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

void DropDsp::fft_1024_r4(float *re, float *im, bool inverse) const
{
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
    // Passes 2, 3, 4, 5: Pure Radix-4 (4^5 = 1024; twid tables span [0, 2*pi) in kN = 2048 entries)
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 16u, inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 64u, inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 256u, inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos, twid_sin, 1024u, inv_sign, inverse);
}

void DropDsp::run_lo_guide_step(uint32_t phase4)
{
    const uint32_t lo_mask = kLoN - 1u;

    if (phase4 == 0u) {
        // Phase 0: Window lo_ring into lo_fft + Radix-4 pass 1 (len=4)
        for (uint32_t r = 0u; r < kLoHalfN; ++r) {
            const uint32_t br2 = 2u * lo_bitrev[r];
            const uint32_t n0 = br2 & lo_mask;
            const uint32_t n1 = (n0 + 1u) & lo_mask;
            lo_fft_re[r] = lo_ring[(lo_wr + n0) & lo_mask] * lo_wa[n0];
            lo_fft_im[r] = lo_ring[(lo_wr + n1) & lo_mask] * lo_wa[n1];
        }
        for (uint32_t i = 0u; i < kLoHalfN; i += 4u) {
            const float x0r = lo_fft_re[i],      x0i = lo_fft_im[i];
            const float x1r = lo_fft_re[i + 1u], x1i = lo_fft_im[i + 1u];
            const float x2r = lo_fft_re[i + 2u], x2i = lo_fft_im[i + 2u];
            const float x3r = lo_fft_re[i + 3u], x3i = lo_fft_im[i + 3u];
            const float t0r = x0r + x2r, t0i = x0i + x2i;
            const float t1r = x0r - x2r, t1i = x0i - x2i;
            const float t2r = x1r + x3r, t2i = x1i + x3i;
            const float t3r = x1r - x3r, t3i = x1i - x3i;
            lo_fft_re[i]      = t0r + t2r; lo_fft_im[i]      = t0i + t2i;
            lo_fft_re[i + 1u] = t1r + t3i; lo_fft_im[i + 1u] = t1i - t3r;
            lo_fft_re[i + 2u] = t0r - t2r; lo_fft_im[i + 2u] = t0i - t2i;
            lo_fft_re[i + 3u] = t1r - t3i; lo_fft_im[i + 3u] = t1i + t3r;
        }
        return;
    }

    if (phase4 == 1u) {
        // Phase 1: Pass 2 (len=16, tw stride=2 in kN=2048? kLoHalfN=512 -> tw_step = kLoHalfN/len; twid index *= 4 to match 2048 LUT)
        for (uint32_t i = 0u; i < kLoHalfN; i += 16u) {
            uint32_t idx1 = 0u;
            const uint32_t tw_step = kN / 16u;  // 2048 / 16 = 128
            for (uint32_t j = 0u; j < 4u; ++j) {
                const uint32_t idx2 = (idx1 << 1u) & (kN - 1u);
                const uint32_t idx3 = (idx1 + idx2) & (kN - 1u);
                const float w1r = twid_cos[idx1], w1i = -twid_sin[idx1];
                const float w2r = twid_cos[idx2], w2i = -twid_sin[idx2];
                const float w3r = twid_cos[idx3], w3i = -twid_sin[idx3];
                const uint32_t p0 = i + j, p1 = p0 + 4u, p2 = p0 + 8u, p3 = p0 + 12u;
                const float x0r = lo_fft_re[p0], x0i = lo_fft_im[p0];
                const float x1r = lo_fft_re[p1] * w1r - lo_fft_im[p1] * w1i;
                const float x1i = lo_fft_re[p1] * w1i + lo_fft_im[p1] * w1r;
                const float x2r = lo_fft_re[p2] * w2r - lo_fft_im[p2] * w2i;
                const float x2i = lo_fft_re[p2] * w2i + lo_fft_im[p2] * w2r;
                const float x3r = lo_fft_re[p3] * w3r - lo_fft_im[p3] * w3i;
                const float x3i = lo_fft_re[p3] * w3i + lo_fft_im[p3] * w3r;
                const float t0r = x0r + x2r, t0i = x0i + x2i, t1r = x0r - x2r, t1i = x0i - x2i;
                const float t2r = x1r + x3r, t2i = x1i + x3i, t3r = x1r - x3r, t3i = x1i - x3i;
                lo_fft_re[p0] = t0r + t2r; lo_fft_im[p0] = t0i + t2i;
                lo_fft_re[p1] = t1r + t3i; lo_fft_im[p1] = t1i - t3r;
                lo_fft_re[p2] = t0r - t2r; lo_fft_im[p2] = t0i - t2i;
                lo_fft_re[p3] = t1r - t3i; lo_fft_im[p3] = t1i + t3r;
                idx1 += tw_step;
            }
        }
        // Pass 3: Radix-2 (len=32, tw_step = kN/32 = 64)
        for (uint32_t i = 0u; i < kLoHalfN; i += 32u) {
            uint32_t idx = 0u;
            for (uint32_t j = 0u; j < 16u; ++j) {
                const float wr = twid_cos[idx], wi = -twid_sin[idx];
                const uint32_t p0 = i + j, p1 = p0 + 16u;
                const float ur = lo_fft_re[p0], ui = lo_fft_im[p0];
                const float vr = lo_fft_re[p1] * wr - lo_fft_im[p1] * wi;
                const float vi = lo_fft_re[p1] * wi + lo_fft_im[p1] * wr;
                lo_fft_re[p0] = ur + vr; lo_fft_im[p0] = ui + vi;
                lo_fft_re[p1] = ur - vr; lo_fft_im[p1] = ui - vi;
                idx += (kN / 32u);
            }
        }
        return;
    }

    if (phase4 == 2u) {
        // Passes 4 & 5: Radix-4 (len=128, 512) using 2048 twiddles (4x scaled -> pass tw_n = kN with lo_tw_step = kN/len)
        for (uint32_t len = 128u; len <= 512u; len <<= 2u) {
            const uint32_t q = len >> 2u;
            const uint32_t tw_step = kN / len;
            for (uint32_t i = 0u; i < kLoHalfN; i += len) {
                uint32_t idx1 = 0u;
                for (uint32_t j = 0u; j < q; ++j) {
                    const uint32_t idx2 = (idx1 << 1u) & (kN - 1u);
                    const uint32_t idx3 = (idx1 + idx2) & (kN - 1u);
                    const float w1r = twid_cos[idx1], w1i = -twid_sin[idx1];
                    const float w2r = twid_cos[idx2], w2i = -twid_sin[idx2];
                    const float w3r = twid_cos[idx3], w3i = -twid_sin[idx3];
                    const uint32_t p0 = i + j, p1 = p0 + q, p2 = p1 + q, p3 = p2 + q;
                    const float x0r = lo_fft_re[p0], x0i = lo_fft_im[p0];
                    const float x1r = lo_fft_re[p1] * w1r - lo_fft_im[p1] * w1i;
                    const float x1i = lo_fft_re[p1] * w1i + lo_fft_im[p1] * w1r;
                    const float x2r = lo_fft_re[p2] * w2r - lo_fft_im[p2] * w2i;
                    const float x2i = lo_fft_re[p2] * w2i + lo_fft_im[p2] * w2r;
                    const float x3r = lo_fft_re[p3] * w3r - lo_fft_im[p3] * w3i;
                    const float x3i = lo_fft_re[p3] * w3i + lo_fft_im[p3] * w3r;
                    const float t0r = x0r + x2r, t0i = x0i + x2i, t1r = x0r - x2r, t1i = x0i - x2i;
                    const float t2r = x1r + x3r, t2i = x1i + x3i, t3r = x1r - x3r, t3i = x1i - x3i;
                    lo_fft_re[p0] = t0r + t2r; lo_fft_im[p0] = t0i + t2i;
                    lo_fft_re[p1] = t1r + t3i; lo_fft_im[p1] = t1i - t3r;
                    lo_fft_re[p2] = t0r - t2r; lo_fft_im[p2] = t0i - t2i;
                    lo_fft_re[p3] = t1r - t3i; lo_fft_im[p3] = t1i + t3r;
                    idx1 += tw_step;
                }
            }
        }
        return;
    }

    // Phase 3: Real-FFT low-band unpack (bins 1..kLoSpecMax+2) & sub-bin MR peak guide extraction
    lo_mag[0] = 0.0f;
    lo_mag[1] = 0.0f;
    float lo_max = 0.0f;
    for (uint32_t k = 2u; k <= kLoSpecMax + 2u; ++k) {
        const uint32_t nk = kLoHalfN - k;
        const float ar = lo_fft_re[k], ai = lo_fft_im[k];
        const float br = lo_fft_re[nk], bi = -lo_fft_im[nk];
        const float er = 0.5f * (ar + br);
        const float ei = 0.5f * (ai + bi);
        const float or_ = 0.5f * (ai - bi);
        const float oi  = 0.5f * (br - ar);
        // kLoN = 1024 -> twid index in kN = 2048 is 2*k
        const float wc = twid_cos[2u * k];
        const float ws_ = -twid_sin[2u * k];
        const float re_k = er + (wc * or_ - ws_ * oi);
        const float im_k = ei + (wc * oi + ws_ * or_);
        const float m = fast_hypot_l1(re_k, im_k);
        lo_mag[k] = m;
        if (m > lo_max) lo_max = m;
    }

    uint32_t np = 0u;
    const float lo_floor = lo_max * 0.025f + 0.05f;
    for (uint32_t k = 4u; k <= kLoSpecMax; ++k) {  // >= 47 Hz
        const float m = lo_mag[k];
        if (m > lo_floor && m >= lo_mag[k - 1u] && m >= lo_mag[k + 1u]) {
            const float ml = lo_mag[k - 1u];
            const float mr = lo_mag[k + 1u];
            const float denom = ml - 2.0f * m + mr;
            float delta = 0.0f;
            if (absf(denom) > 1e-6f) {
                delta = clampf(0.5f * (ml - mr) / denom, -0.5f, 0.5f);
            }
            if (np < kLoMaxPeaks) {
                // Exact 2:1 bin correspondence: 11.71875 Hz/bin -> 23.4375 Hz/bin = 0.5x
                lo_peak_k48[np] = 0.5f * (static_cast<float>(k) + delta);
                lo_peak_amp[np] = m;
                ++np;
            }
        }
    }
    lo_n_peaks = np;
}

void DropDsp::run_main_stage0()
{
    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t nc = kN - kWaTail;
    const uint32_t mask = kN - 1u;

    hist_idx ^= 1u;
    const uint32_t cur = hist_idx;
    const uint32_t prv = hist_idx ^ 1u;
    float *spec_re = spec_buf_re[cur];
    float *spec_im = spec_buf_im[cur];
    const float *prev_spec_re = spec_buf_re[prv];
    const float *prev_spec_im = spec_buf_im[prv];
    float *mag = mag_buf[cur];
    const float *prev_mag = mag_buf[prv];

    // 1. Load 48kHz windowed frame directly into bit-reversed out_re/im & run 1024-pt complex Radix-4 FFT
    for (uint32_t r = 0u; r < kHalfN; ++r) {
        const uint32_t br2 = 2u * bitrev[r];
        const uint32_t n0 = (br2 + nc) & mask;
        const uint32_t n1 = (n0 + 1u) & mask;
        out_re[r] = in_ring[(in_wr + n0) & mask] * wa[n0];
        out_im[r] = in_ring[(in_wr + n1) & mask] * wa[n1];
    }

    fft_1024_r4(out_re, out_im, false);

    // Unpack 2048-pt Real FFT spectrum into compact history spec_buf[0..kOutZeroLen-1] (saves >5 KB DTCM)
    {
        const uint32_t mid = kHalfN >> 1u;
        const float z0r = out_re[0], z0i = out_im[0];
        spec_re[0] = z0r + z0i;
        spec_im[0] = 0.0f;
        spec_re[mid] = out_re[mid];
        spec_im[mid] = -out_im[mid];

#if ITG_DROP_BENCH_PASSTHROUGH
        out_re[0] = spec_re[0];
        out_im[0] = 0.0f;
        out_im[mid] = -out_im[mid];
#endif

        for (uint32_t k = 1u; k < mid; ++k) {
            const uint32_t nk = kHalfN - k;
            const float ar = out_re[k], ai = out_im[k];
            const float br = out_re[nk], bi = -out_im[nk];
            const float er = 0.5f * (ar + br);
            const float ei = 0.5f * (ai + bi);
            const float or_ = 0.5f * (ai - bi);
            const float oi  = 0.5f * (br - ar);

            const float wc = twid_cos[k];
            const float ws_ = -twid_sin[k];
            const float tr = wc * or_ - ws_ * oi;
            const float ti = wc * oi  + ws_ * or_;

            spec_re[k] = er + tr;
            spec_im[k] = ei + ti;
            if (nk < kOutZeroLen) {
                spec_re[nk] = er - tr;
                spec_im[nk] = -ei + ti;
            }
#if ITG_DROP_BENCH_PASSTHROUGH
            out_re[k]  = er + tr;
            out_im[k]  = ei + ti;
            out_re[nk] = er - tr;
            out_im[nk] = -ei + ti;
#endif
        }
    }

#if ITG_DROP_BENCH_PASSTHROUGH
    // Full half-spectrum already unpacked directly in out_re/im
#else
    const uint32_t k_lim = kSpecMax;
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float clarity = clarity_pct * 0.01f;
    const float attack = attack_pct * 0.01f;

    float max_mag = 0.0f;
    float hf_flux = 0.0f;
    float hf_mag_sum = 0.0f;
    float total_mag = 0.0f;

    mag[0] = 0.0f;
    mag[1] = 0.0f;
    for (uint32_t k = 2u; k <= k_lim + 2u; ++k) {
        const float m = fast_hypot_l1(spec_re[k], spec_im[k]);
        mag[k] = m;
        total_mag += m;
        if (m > max_mag) max_mag = m;
        if (k >= 32u) {  // >= 750 Hz HF flux
            hf_mag_sum += m;
            const float diff = m - prev_mag[k];
            if (diff > 0.0f) hf_flux += diff;
        }
    }

    // 2. Strict onset/transient detector (kH = 128 -> 2.67ms/hop)
    bool onset_trig = false;
    if (onset_cooldown > 0u) --onset_cooldown;
    if (attack > 0.01f && onset_cooldown == 0u &&
        total_mag > prev_total_mag * 1.12f &&
        hf_flux > 2.60f * prev_hf_flux && hf_flux > 0.25f * hf_mag_sum &&
        hf_flux > 2.0f && max_mag > 0.35f) {
        onset_trig = true;
        transient_hold = 2u;   // ~5.3 ms @ 2.67 ms/hop
        onset_cooldown = 18u;  // ~48 ms refractory holdoff
    }
    prev_hf_flux += (hf_flux - prev_hf_flux) * 0.16f;
    prev_total_mag += (total_mag - prev_total_mag) * 0.25f;
    const bool in_transient = (transient_hold > 0u);
    if (transient_hold > 0u) --transient_hold;

    // 3. Peak extraction (48 kHz wide band up to 15.94 kHz, down to -54 dB, max 96 peaks)
    uint16_t peaks[kMaxPeaks];
    uint32_t n_peaks = 0u;
    const float rel_floor = max_mag * 2e-3f;
    const float peak_floor = (rel_floor > 2e-3f) ? rel_floor : 2e-3f;
    for (uint32_t k = 2u; k < k_lim; ++k) {
        const float m = mag[k];
        if (m > peak_floor && m >= mag[k - 1u] && m >= mag[k + 1u]) {
            if (n_peaks < kMaxPeaks) {
                peaks[n_peaks++] = static_cast<uint16_t>(k);
            }
        }
    }

    // 4a. Precision Sub-Bin + MR-Guided Same-Bin Phase Lock & [p-2..p+2] Phase Propagation
    stage_n_peaks = 0u;
    if (n_peaks > 0u && max_mag > 1e-4f) {
        const float nom_scale = kTwoPi * static_cast<float>(kH) / static_cast<float>(kN);
        uint32_t prev_b_end = 2u;
        float next_psi[kMaxPeaks];
        float next_rot_ang[kMaxPeaks];

        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = peaks[pi];
            uint32_t b_end = k_lim;
            if (pi + 1u < n_peaks) {
                const uint32_t p_next = peaks[pi + 1u];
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
            uint32_t roi_s = prev_b_end;
            uint32_t roi_e = b_end;
            prev_b_end = b_end;

            bool mr_tight = false;
            const float ml = mag[p - 1u], mc = mag[p], mr = mag[p + 1u];
            const float denom = ml - 2.0f * mc + mr;
            const float delta_p = (absf(denom) > 1e-6f) ? clampf(0.5f * (ml - mr) / denom, -0.5f, 0.5f) : 0.0f;
            float k_exact = static_cast<float>(p) + delta_p;

            if (p <= 42u && lo_n_peaks > 0u) {
                uint32_t near_cnt = 0u;
                float best_k48 = k_exact;
                float best_d = 1.25f;
                for (uint32_t li = 0u; li < lo_n_peaks; ++li) {
                    const float d = absf(lo_peak_k48[li] - k_exact);
                    if (d < 1.25f) {
                        ++near_cnt;
                        if (d < best_d) {
                            best_d = d;
                            best_k48 = lo_peak_k48[li];
                        }
                    }
                }
                if (near_cnt == 1u && best_d < 0.85f) {
                    k_exact = 0.65f * best_k48 + 0.35f * k_exact;
                } else if (near_cnt >= 2u) {
                    mr_tight = true;
                }
            }

            if (mr_tight || (pi > 0u && (p - peaks[pi - 1u]) <= 7u)) {
                if (p > 1u && roi_s < p - 1u) roi_s = p - 1u;
            }
            if (mr_tight || (pi + 1u < n_peaks && (peaks[pi + 1u] - p) <= 7u)) {
                if (roi_e > p + 2u) roi_e = p + 2u;
            }
            stage_roi_s[pi] = static_cast<uint16_t>(roi_s);
            stage_roi_e[pi] = static_cast<uint16_t>(roi_e);

            // Same-bin phase derivative cur[p] vs prev[p] eliminates asymmetric-window bin-flip jumps
            const float cur_re = spec_re[p];
            const float cur_im = spec_im[p];
            const float pr = prev_spec_re[p];
            const float pii = prev_spec_im[p];
            const float zr = cur_re * pr + cur_im * pii;
            const float zi = cur_im * pr - cur_re * pii;

            const float nom_p = k_exact * nom_scale;
            const float dphi = fast_atan2f(zi, zr);
            const float dev = wrap_pi(dphi - nom_p);
            const float true_adv = nom_p + dev;

            const float theta_cur = fast_atan2f(cur_im, cur_re);
            float psi = wrap_pi(synth_angle[p] + alpha * true_adv);
            if (onset_trig && p >= 32u && attack > 0.01f) {
                psi = wrap_pi(psi + attack * wrap_pi(theta_cur - psi));
            }

            const float rot_ang = wrap_pi(psi - theta_cur);
            next_psi[pi] = psi;
            next_rot_ang[pi] = rot_ang;
            lut_sincos(rot_ang, twid_cos, twid_sin, kN - 1u, stage_rot_re[pi], stage_rot_im[pi]);
        }

        // Propagate per-bin phase across [p-2..p+2] in Stage 0; scatter moves to Stage 1
        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = peaks[pi];
            const float rot_ang = next_rot_ang[pi];
            const uint32_t roi_s = stage_roi_s[pi];
            const uint32_t roi_e = stage_roi_e[pi];

            synth_angle[p] = next_psi[pi];
            if (p >= 4u && p - 2u >= roi_s) {
                synth_angle[p - 2u] = wrap_pi(fast_atan2f(spec_im[p - 2u], spec_re[p - 2u]) + rot_ang);
            }
            if (p > 2u && p - 1u >= roi_s) {
                synth_angle[p - 1u] = wrap_pi(fast_atan2f(spec_im[p - 1u], spec_re[p - 1u]) + rot_ang);
            }
            if (p + 1u < roi_e) {
                synth_angle[p + 1u] = wrap_pi(fast_atan2f(spec_im[p + 1u], spec_re[p + 1u]) + rot_ang);
            }
            if (p + 2u < roi_e) {
                synth_angle[p + 2u] = wrap_pi(fast_atan2f(spec_im[p + 2u], spec_re[p + 2u]) + rot_ang);
            }
        }
        stage_n_peaks = n_peaks;
    } else {
        for (uint32_t k = 0u; k <= k_lim + 2u; ++k) synth_angle[k] = 0.0f;
    }

    stage_max_mag = max_mag;
    stage_attack = attack;
    stage_in_transient = in_transient;
    stage_klim = k_lim;
#endif
}

void DropDsp::run_main_stage1()
{
    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t mask = kN - 1u;

#if !ITG_DROP_BENCH_PASSTHROUGH
    const uint32_t cur = hist_idx;
    const float *spec_re = spec_buf_re[cur];
    const float *spec_im = spec_buf_im[cur];
    const float *mag = mag_buf[cur];
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float clarity = clarity_pct * 0.01f;
    const float max_mag = stage_max_mag;
    const float attack = stage_attack;
    const bool in_transient = stage_in_transient;
    const uint32_t k_lim = stage_klim;

    // 4b. Clear entire half-spectrum & scatter rotated bins via contiguous 129x8 Sinc LUT (balanced in Stage 1)
    for (uint32_t k = 0u; k < kHalfN; ++k) {
        out_re[k] = 0.0f;
        out_im[k] = 0.0f;
    }

    if (stage_n_peaks > 0u && max_mag > 1e-4f) {
        const float rel_skip = max_mag * 2e-5f;
        const float bin_skip = (rel_skip > 5e-4f) ? rel_skip : 5e-4f;
        for (uint32_t pi = 0u; pi < stage_n_peaks; ++pi) {
            const uint32_t roi_s = stage_roi_s[pi];
            const uint32_t roi_e = stage_roi_e[pi];
            const float rot_re = stage_rot_re[pi];
            const float rot_im = stage_rot_im[pi];
            for (uint32_t k = roi_s; k < roi_e; ++k) {
                if (mag[k] < bin_skip) continue;
                const float xkr = spec_re[k];
                const float xki = spec_im[k];
                const float yr = xkr * rot_re - xki * rot_im;
                const float yi = xkr * rot_im + xki * rot_re;

                const SincBin sb = lut_bin[k];
                const int32_t m0 = sb.m0;
                const float *w = kernel_lut[sb.kidx];
                if (m0 >= 5) {
                    out_re[m0 - 3] += yr * w[0]; out_im[m0 - 3] += yi * w[0];
                    out_re[m0 - 2] += yr * w[1]; out_im[m0 - 2] += yi * w[1];
                    out_re[m0 - 1] += yr * w[2]; out_im[m0 - 1] += yi * w[2];
                    out_re[m0]     += yr * w[3]; out_im[m0]     += yi * w[3];
                    out_re[m0 + 1] += yr * w[4]; out_im[m0 + 1] += yi * w[4];
                    out_re[m0 + 2] += yr * w[5]; out_im[m0 + 2] += yi * w[5];
                    out_re[m0 + 3] += yr * w[6]; out_im[m0 + 3] += yi * w[6];
                    out_re[m0 + 4] += yr * w[7]; out_im[m0 + 4] += yi * w[7];
                } else {
                    for (int32_t j = 0; j < 8; ++j) {
                        const int32_t dst_b = m0 + (j - 3);
                        if (dst_b >= 2) {
                            out_re[dst_b] += yr * w[j];
                            out_im[dst_b] += yi * w[j];
                        }
                    }
                }
            }
        }
    }

    // 5. Continuous 32-band Smooth Formant Envelope (CLARITY)
    if (clarity > 0.01f && max_mag > 1e-4f) {
        float env_in[kFormantBands];
        float env_out[kFormantBands];
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            const uint32_t b0 = kClarityEdges[b];
            const uint32_t b1 = kClarityEdges[b + 1u];
            float isum = 0.0f, osum = 0.0f;
            for (uint32_t k = b0; k < b1; ++k) {
                isum += mag[k];
                osum += fast_hypot_l1(out_re[k], out_im[k]);
            }
            const float inv_len = (b1 > b0) ? (1.0f / static_cast<float>(b1 - b0)) : 1.0f;
            env_in[b] = isum * inv_len;
            env_out[b] = osum * inv_len;
        }
        smooth_band_env(env_in, kFormantBands);
        smooth_band_env(env_out, kFormantBands);

        const float shift_depth = clampf((1.0f - alpha) * 2.0f, 0.0f, 1.0f);
        const float noise_gate = max_mag * 0.012f + 1e-4f;
        const float gamma_base = clarity * 0.85f;
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            float band_weight = 1.0f;
            if (b < 6u) band_weight = 0.35f + 0.11f * static_cast<float>(b);

            float g = 1.0f;
            if (env_in[b] > noise_gate && env_out[b] > noise_gate) {
                float ratio = (env_in[b] + noise_gate) / (env_out[b] + noise_gate);
                ratio = clampf(ratio, 0.45f, 2.25f);
                g = 1.0f + (gamma_base * band_weight) * (ratio - 1.0f);
            }
            if (b >= 12u && b <= 24u) {
                g *= (1.0f + clarity * shift_depth * 0.24f);
            }
            g = clampf(g, 0.45f, 2.30f);
            clarity_gain_sm[b] += (g - clarity_gain_sm[b]) * 0.14f;
        }

        // Per-bin linear interpolation between smoothed band centers -> step-free continuous EQ
        for (uint32_t k = 2u; k < kClarityCenters[0]; ++k) {
            out_re[k] *= clarity_gain_sm[0];
            out_im[k] *= clarity_gain_sm[0];
        }
        for (uint32_t b = 0u; b + 1u < kFormantBands; ++b) {
            const uint32_t c0 = kClarityCenters[b];
            const uint32_t c1 = kClarityCenters[b + 1u];
            const float g0 = clarity_gain_sm[b];
            const float g1 = clarity_gain_sm[b + 1u];
            if (c1 > c0) {
                const float dg = (g1 - g0) / static_cast<float>(c1 - c0);
                float gk = g0;
                for (uint32_t k = c0; k < c1; ++k) {
                    out_re[k] *= gk;
                    out_im[k] *= gk;
                    gk += dg;
                }
            }
        }
        const float g_hi = clarity_gain_sm[kFormantBands - 1u];
        for (uint32_t k = kClarityCenters[kFormantBands - 1u]; k < kOutZeroLen; ++k) {
            out_re[k] *= g_hi;
            out_im[k] *= g_hi;
        }
    }

    // 6. Unpitched attack transient HF preservation
    if (in_transient && attack > 0.01f) {
        const float hf_blend = attack * 0.14f;
        for (uint32_t k = 128u; k < k_lim; ++k) {
            out_re[k] += spec_re[k] * hf_blend;
            out_im[k] += spec_im[k] * hf_blend;
        }
    }

    out_re[0] = 0.0f; out_im[0] = 0.0f;
    out_re[1] = 0.0f; out_im[1] = 0.0f;
#endif

    // 7. Inverse Real FFT (1024 complex Radix-4) & Synchronous Short-Window OLA (M=192 @ 48kHz)
    {
        // Pack Hermitian out_re/out_im into bit-reversed complex buffer (reuse spec_buf_re/im[0]? No, preserve spec_buf for next hop! Wait: use out_re/im via scratch? Need 2048-float scratch OR reverse in-place carefully!)
        // Wait: preserve spec_buf[0] and spec_buf[1]! Notice we only have out_re/im (no ifft_re/im in DropDsp.hpp -> pack carefully in pairs or temporary swap!).
        // Better: real_fft_inv reads k & nk simultaneously; permuting via mag/phase or adding tiny local stack?
        // Actually in-place symmetry: (k, nk) depend ONLY on each other, and mid/0 depend only on themselves!
        // Compute transformed pairs in out_re/im in place FIRST, then in-place bit-reverse permute before fft_1024_r4(inverse=true)!
        const uint32_t mid = kHalfN >> 1u;
        const float y0 = out_re[0];
        out_re[0] = 0.5f * y0;
        out_im[0] = 0.5f * y0;  // nyq_re == 0
        out_im[mid] = -out_im[mid];

        for (uint32_t k = 1u; k < mid; ++k) {
            const uint32_t nk = kHalfN - k;
            const float ykr = out_re[k],  yki = out_im[k];
            const float ynr = out_re[nk], yni = -out_im[nk];
            const float er = 0.5f * (ykr + ynr);
            const float ei = 0.5f * (yki + yni);
            const float dr = 0.5f * (ykr - ynr);
            const float di = 0.5f * (yki - yni);

            const float wc = twid_cos[k];
            const float ws_ = twid_sin[k];
            const float or_ = wc * dr - ws_ * di;
            const float oi  = wc * di + ws_ * dr;

            out_re[k]  = er - oi;
            out_im[k]  = ei + or_;
            out_re[nk] = er + oi;
            out_im[nk] = -ei + or_;
        }

        // Exact involution bit-reversal in place (skip half of pairs via i < bitrev[i])
        for (uint32_t i = 0u; i < kHalfN; ++i) {
            const uint32_t j = bitrev[i];
            if (i < j) {
                const float tr = out_re[i]; out_re[i] = out_re[j]; out_re[j] = tr;
                const float ti = out_im[i]; out_im[i] = out_im[j]; out_im[j] = ti;
            }
        }

        fft_1024_r4(out_re, out_im, true);
    }

    const uint32_t ola_mask = kOlaCap - 1u;
    for (uint32_t m = 0u; m < kM; ++m) {
        const uint32_t t = (m + kN + kWaTail - kM) & mask;
        const float samp = (t & 1u) ? out_im[t >> 1u] : out_re[t >> 1u];
        const uint32_t dst = (ola_rd + m) & ola_mask;
        ola_ring[dst] += samp * ws[m];
    }
}

void DropDsp::process(const float *in, float *out, uint32_t frames)
{
    const uint32_t in_mask = kN - 1u;
    const uint32_t lo_mask = kLoN - 1u;
    const uint32_t ola_mask = kOlaCap - 1u;
    const uint32_t dry_mask = kDryCap - 1u;
    const uint32_t dry_comp_delay = total_latency_48k;
    const bool mix_dry = (drop_step == DROP_OD);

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

        // 1. 48 kHz 35 Hz Butterworth HPF (direct, zero HB decimation delay!)
        const float y_hp = hpf_b0 * x + hpf_z1;
        const float z1n = hpf_b1 * x - hpf_a1 * y_hp + hpf_z2;
        const float z2n = hpf_b2 * x - hpf_a2 * y_hp;
        hpf_z1 = (resona_fabsf(z1n) < 1e-20f) ? 0.0f : z1n;
        hpf_z2 = (resona_fabsf(z2n) < 1e-20f) ? 0.0f : z2n;

        // 2. Parallel 4x anti-alias LPF + Decimation to 12 kHz low-band guide ring
        const float y_lo = lo_lpf_b0 * y_hp + lo_lpf_z1;
        const float lz1n = lo_lpf_b1 * y_hp - lo_lpf_a1 * y_lo + lo_lpf_z2;
        const float lz2n = lo_lpf_b2 * y_hp - lo_lpf_a2 * y_lo;
        lo_lpf_z1 = (resona_fabsf(lz1n) < 1e-20f) ? 0.0f : lz1n;
        lo_lpf_z2 = (resona_fabsf(lz2n) < 1e-20f) ? 0.0f : lz2n;
        if (++decim4_cnt >= 4u) {
            decim4_cnt = 0u;
            lo_ring[lo_wr] = y_lo;
            lo_wr = (lo_wr + 1u) & lo_mask;
        }

        // 3. Main 48 kHz STFT ring + 2-stage 64-sample interleaved execution (kH = 128)
        in_ring[in_wr] = y_hp;
        in_wr = (in_wr + 1u) & in_mask;
        ++hop_cnt;

        if (hop_cnt == (kH >> 1u)) {
            run_main_stage0();
        } else if (hop_cnt >= kH) {
            hop_cnt = 0u;
            run_lo_guide_step(lo_sched_phase);
            lo_sched_phase = (lo_sched_phase + 1u) & 3u;
            run_main_stage1();
        }

        const float wet_48k = ola_ring[ola_rd];
        ola_ring[ola_rd] = 0.0f;
        ola_rd = (ola_rd + 1u) & ola_mask;

        const float active_out = mix_dry ? (0.58f * x_delayed + 0.68f * wet_48k) : wet_48k;
        float y = x * (1.0f - bypass_fade) + active_out * bypass_fade;
        if (!(y == y) || resona_fabsf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}
