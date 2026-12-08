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
// DropDsp.cpp: v0.8.3 C++17 Templated 48kHz Hybrid Polyphonic Drop Shifter (Dual-Band MR-STFT SMOOTH + Low-CPU/Latency WSOLA TIGHT).
#include "DropDsp.hpp"
#include <resona/math.h>

namespace {

constexpr float kTwoPi = 6.28318530717959f;
constexpr float kPi = 3.14159265358979f;
constexpr float kInvTwoPi = 1.0f / kTwoPi;
constexpr uint32_t kTwidN = DropDsp::kMaxN;                 // 2048
constexpr uint32_t kTwidMask = kTwidN - 1u;                 // 2047
constexpr uint32_t kSinOff = kTwidN - (kTwidN >> 2u);       // +3*N/4 == -N/4 (cos(x - pi/2) = sin(x))

static void zero_floats(float *dst, uint32_t count)
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((noinline, optimize("no-tree-loop-distribute-patterns")));
#else
    ;
#endif
static void zero_floats(float *dst, uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) {
        dst[i] = 0.0f;
    }
}

inline float absf(float x) __attribute__((always_inline));
inline float absf(float x)
{
    return x < 0.0f ? -x : x;
}

inline float clampf(float x, float lo, float hi) __attribute__((always_inline));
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

inline float twid_sin_at(const float *twid_cos, uint32_t idx) __attribute__((always_inline));
inline float twid_sin_at(const float *twid_cos, uint32_t idx)
{
    return twid_cos[(idx + kSinOff) & kTwidMask];
}

inline void lut_sincos(float angle_rad, const float *twid_cos, float &out_c, float &out_s) __attribute__((always_inline));
inline void lut_sincos(float angle_rad, const float *twid_cos, float &out_c, float &out_s)
{
    const float scaled = angle_rad * (static_cast<float>(kTwidN) * kInvTwoPi);
    const int32_t ii = static_cast<int32_t>(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
    const uint32_t idx = static_cast<uint32_t>(ii) & kTwidMask;
    out_c = twid_cos[idx];
    out_s = twid_cos[(idx + kSinOff) & kTwidMask];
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

inline float fast_hypot_l1(float re, float im) __attribute__((always_inline));
inline float fast_hypot_l1(float re, float im)
{
    const float ar = absf(re);
    const float ai = absf(im);
    return (ar > ai) ? (ar + 0.414f * ai) : (ai + 0.414f * ar);
}

// 32 Bark-scaled perceptual bands covering ~70 Hz (bin 3) to ~15.5 kHz (bin 660) @ N=2048, 48 kHz.
// LF band (@ 24 kHz) uses kClarityScale=2 (11.72 Hz/bin); HF band (@ 48 kHz) uses kClarityScale=1 (23.44 Hz/bin).
constexpr uint16_t kClarityEdges[DropDsp::kFormantBands + 1u] = {
    3,   5,   7,   9,   12,  15,  18,  22,  26,  31,  37,  44,
    52,  61,  72,  84,  98,  114, 132, 152, 174, 198, 224, 252,
    284, 318, 356, 398, 444, 494, 546, 600, 660
};

constexpr uint16_t kClarityCenters[DropDsp::kFormantBands] = {
    4,   6,   8,   10,  13,  16,  20,  24,  28,  34,  40,  48,
    56,  66,  78,  91,  106, 123, 142, 163, 186, 211, 238, 268,
    301, 337, 377, 421, 469, 520, 573, 630
};

template <bool Inverse>
static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len) __attribute__((always_inline));
template <bool Inverse>
static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len)
{
    const uint32_t q = len >> 2u;
    const uint32_t tw_step = kTwidN / len;

    for (uint32_t i = 0u; i < len_c; i += len) {
        const uint32_t p0 = i;
        const uint32_t p1 = p0 + q;
        const uint32_t p2 = p1 + q;
        const uint32_t p3 = p2 + q;

        const float x0r = re[p0], x0i = im[p0];
        const float x1r = re[p1], x1i = im[p1];
        const float x2r = re[p2], x2i = im[p2];
        const float x3r = re[p3], x3i = im[p3];

        const float t0r = x0r + x2r, t0i = x0i + x2i;
        const float t1r = x0r - x2r, t1i = x0i - x2i;
        const float t2r = x1r + x3r, t2i = x1i + x3i;
        const float t3r = x1r - x3r, t3i = x1i - x3i;

        if constexpr (Inverse) {
            re[p0] = t0r + t2r; im[p0] = t0i + t2i;
            re[p1] = t1r - t3i; im[p1] = t1i + t3r;
            re[p2] = t0r - t2r; im[p2] = t0i - t2i;
            re[p3] = t1r + t3i; im[p3] = t1i - t3r;
        } else {
            re[p0] = t0r + t2r; im[p0] = t0i + t2i;
            re[p1] = t1r + t3i; im[p1] = t1i - t3r;
            re[p2] = t0r - t2r; im[p2] = t0i - t2i;
            re[p3] = t1r - t3i; im[p3] = t1i + t3r;
        }
    }

    uint32_t idx1 = tw_step;
    for (uint32_t j = 1u; j < q; ++j) {
        const uint32_t idx2 = (idx1 << 1u) & kTwidMask;
        const uint32_t idx3 = (idx1 + idx2) & kTwidMask;
        const float w1r = twid_cos[idx1], s1 = twid_sin_at(twid_cos, idx1);
        const float w2r = twid_cos[idx2], s2 = twid_sin_at(twid_cos, idx2);
        const float w3r = twid_cos[idx3], s3 = twid_sin_at(twid_cos, idx3);
        const float w1i = Inverse ? s1 : -s1;
        const float w2i = Inverse ? s2 : -s2;
        const float w3i = Inverse ? s3 : -s3;

        for (uint32_t i = j; i < len_c; i += len) {
            const uint32_t p0 = i;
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

            if constexpr (Inverse) {
                re[p0] = t0r + t2r; im[p0] = t0i + t2i;
                re[p1] = t1r - t3i; im[p1] = t1i + t3r;
                re[p2] = t0r - t2r; im[p2] = t0i - t2i;
                re[p3] = t1r + t3i; im[p3] = t1i - t3r;
            } else {
                re[p0] = t0r + t2r; im[p0] = t0i + t2i;
                re[p1] = t1r + t3i; im[p1] = t1i - t3r;
                re[p2] = t0r - t2r; im[p2] = t0i - t2i;
                re[p3] = t1r - t3i; im[p3] = t1i + t3r;
            }
        }
        idx1 += tw_step;
    }
}

#if defined(__GNUC__) && !defined(__clang__)
#define ITG_HOT_OPT __attribute__((optimize("O3,no-tree-loop-distribute-patterns")))
#else
#define ITG_HOT_OPT
#endif

static void radix4_4_16_fused_stage(float *re, float *im, uint32_t len_c, bool inverse)
#if defined(__GNUC__) && !defined(__clang__)
    __attribute__((noinline, optimize("O3,no-tree-loop-distribute-patterns")));
#else
    __attribute__((noinline));
#endif
static void radix4_4_16_fused_stage(float *re, float *im, uint32_t len_c, bool inverse)
{
    const float inv_sign = inverse ? 1.0f : -1.0f;
    constexpr float kC1 = 0.9238795325f;
    constexpr float kS1 = 0.3826834324f;
    constexpr float kD  = 0.7071067812f;
    const float s1 = inv_sign * kS1;
    const float c1 = kC1;
    const float d  = inv_sign * kD;

    for (uint32_t i = 0u; i < len_c; i += 16u) {
        float yr[16], yi[16];
        for (uint32_t g = 0u; g < 16u; g += 4u) {
            const uint32_t p = i + g;
            const float x0r = re[p],      x0i = im[p];
            const float x1r = re[p + 1u], x1i = im[p + 1u];
            const float x2r = re[p + 2u], x2i = im[p + 2u];
            const float x3r = re[p + 3u], x3i = im[p + 3u];
            const float t0r = x0r + x2r, t0i = x0i + x2i;
            const float t1r = x0r - x2r, t1i = x0i - x2i;
            const float t2r = x1r + x3r, t2i = x1i + x3i;
            const float t3r = x1r - x3r, t3i = x1i - x3i;
            const float j3r = inverse ? -t3i : t3i;
            const float j3i = inverse ? t3r : -t3r;
            yr[g]      = t0r + t2r; yi[g]      = t0i + t2i;
            yr[g + 1u] = t1r + j3r; yi[g + 1u] = t1i + j3i;
            yr[g + 2u] = t0r - t2r; yi[g + 2u] = t0i - t2i;
            yr[g + 3u] = t1r - j3r; yi[g + 3u] = t1i - j3i;
        }

        auto bfly4 = [&](uint32_t j, float x1r, float x1i, float x2r, float x2i, float x3r, float x3i) __attribute__((always_inline)) {
            const float x0r = yr[j], x0i = yi[j];
            const float t0r = x0r + x2r, t0i = x0i + x2i;
            const float t1r = x0r - x2r, t1i = x0i - x2i;
            const float t2r = x1r + x3r, t2i = x1i + x3i;
            const float t3r = x1r - x3r, t3i = x1i - x3i;
            const float j3r = inverse ? -t3i : t3i;
            const float j3i = inverse ? t3r : -t3r;
            const uint32_t p = i + j;
            re[p]       = t0r + t2r; im[p]       = t0i + t2i;
            re[p + 4u]  = t1r + j3r; im[p + 4u]  = t1i + j3i;
            re[p + 8u]  = t0r - t2r; im[p + 8u]  = t0i - t2i;
            re[p + 12u] = t1r - j3r; im[p + 12u] = t1i - j3i;
        };

        bfly4(0u, yr[4], yi[4], yr[8], yi[8], yr[12], yi[12]);

        {
            const float c3 = kS1, s3 = inv_sign * kC1;
            bfly4(1u,
                  yr[5] * c1 - yi[5] * s1,   yr[5] * s1 + yi[5] * c1,
                  yr[9] * kD - yi[9] * d,    yr[9] * d  + yi[9] * kD,
                  yr[13] * c3 - yi[13] * s3, yr[13] * s3 + yi[13] * c3);
        }

        {
            const float x2r = inverse ? -yi[10] : yi[10];
            const float x2i = inverse ?  yr[10] : -yr[10];
            bfly4(2u,
                  yr[6] * kD - yi[6] * d,      yr[6] * d + yi[6] * kD,
                  x2r, x2i,
                  -yr[14] * kD - yi[14] * d,   yr[14] * d - yi[14] * kD);
        }

        {
            const float c1b = kS1, s1b = inv_sign * kC1;
            bfly4(3u,
                  yr[7] * c1b - yi[7] * s1b,    yr[7] * s1b + yi[7] * c1b,
                  -yr[11] * kD - yi[11] * d,    yr[11] * d - yi[11] * kD,
                  -yr[15] * c1 + yi[15] * s1,   -yr[15] * s1 - yi[15] * c1);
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

static void calc_butterworth_hpf(float fc_hz, float fs_hz, float *c)
{
    const float w0 = kTwoPi * fc_hz / fs_hz;
    const float cs = resona_cosf(w0);
    const float sn = resona_sinf(w0);
    const float alpha_q = sn / (2.0f * 0.70710678f);
    const float a0_inv = 1.0f / (1.0f + alpha_q);
    c[0] = (0.5f * (1.0f + cs)) * a0_inv;   // b0
    c[1] = -(1.0f + cs) * a0_inv;           // b1
    c[2] = c[0];                            // b2
    c[3] = (-2.0f * cs) * a0_inv;           // a1
    c[4] = (1.0f - alpha_q) * a0_inv;       // a2
}

static void calc_highshelf_biquad(float fc_hz, float db_gain, float slope, float fs_hz, float *c)
{
    if (absf(db_gain) < 0.02f) {
        c[0] = 1.0f; c[1] = 0.0f; c[2] = 0.0f; c[3] = 0.0f; c[4] = 0.0f;
        return;
    }
    const float A = resona_exp2f(db_gain * (0.025f * 3.32192809f)); // 10^(dB/40)
    const float w0 = kTwoPi * fc_hz / fs_hz;
    const float cs = resona_cosf(w0);
    const float sn = resona_sinf(w0);
    const float alpha = 0.5f * sn * resona_sqrtf((A + 1.0f / A) * (1.0f / slope - 1.0f) + 2.0f);
    const float two_sqrtA_alpha = 2.0f * resona_sqrtf(A) * alpha;
    const float ap1 = A + 1.0f;
    const float am1 = A - 1.0f;
    const float a0_inv = 1.0f / (ap1 - am1 * cs + two_sqrtA_alpha);
    c[0] = (A * (ap1 + am1 * cs + two_sqrtA_alpha)) * a0_inv;
    c[1] = (-2.0f * A * (am1 + ap1 * cs)) * a0_inv;
    c[2] = (A * (ap1 + am1 * cs - two_sqrtA_alpha)) * a0_inv;
    c[3] = (2.0f * (am1 - ap1 * cs)) * a0_inv;
    c[4] = (ap1 - am1 * cs - two_sqrtA_alpha) * a0_inv;
}

inline float step_biquad(float x, const float *c, float &z1, float &z2)
{
    const float y = c[0] * x + z1;
    const float nz1 = c[1] * x - c[3] * y + z2;
    const float nz2 = c[2] * x - c[4] * y;
    z1 = (absf(nz1) < 1e-20f) ? 0.0f : nz1;
    z2 = (absf(nz2) < 1e-20f) ? 0.0f : nz2;
    return y;
}

template <uint32_t N, uint32_t H, uint32_t M, uint32_t RiseLen>
static void init_band_windows(float *wa, float *ws)
{
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t nc = N - kWaTail;

    for (uint32_t n = 0u; n < RiseLen; ++n) {
        wa[n] = 0.5f * (1.0f - resona_cosf(kPi * static_cast<float>(n) / static_cast<float>(RiseLen)));
    }
    for (uint32_t n = RiseLen; n < nc; ++n) {
        wa[n] = 1.0f;
    }
    for (uint32_t n = nc; n < N; ++n) {
        const float u = static_cast<float>(n - nc) / static_cast<float>(kWaTail);
        wa[n] = 0.5f * (1.0f + resona_cosf(kPi * u));
    }

    for (uint32_t m = 0u; m < M; ++m) {
        const float u = static_cast<float>(m + 1u) / static_cast<float>(M + 1u);
        ws[m] = 0.5f * (1.0f - resona_cosf(kTwoPi * u));
    }
    float colasum[H];
    for (uint32_t r = 0u; r < H; ++r) colasum[r] = 0.0f;
    for (uint32_t m = 0u; m < M; ++m) {
        colasum[m % H] += wa[(N - M) + m] * ws[m];
    }
    const float inv_halfn = 1.0f / static_cast<float>(kHalfN);
    for (uint32_t m = 0u; m < M; ++m) {
        const float s = colasum[m % H];
        if (s > 1e-6f) ws[m] = (ws[m] / s) * inv_halfn;
    }
}

template <bool IsLf, bool IsBass>
constexpr uint32_t band_spec_max()
{
    if constexpr (IsLf) return DropDsp::kLfSpecMax;     // 40 bins (< 469 Hz @ 24 kHz)
    else if constexpr (IsBass) return 340u;             // ~7.97 kHz @ 48 kHz
    else return DropDsp::kHfSpecMax;                    // 512 bins = 12.00 kHz @ 48 kHz
}

template <bool IsLf, bool IsBass>
constexpr uint32_t band_out_zero_len()
{
    if constexpr (IsLf) return 40u;
    else if constexpr (IsBass) return 344u;
    else return 512u;
}

}  // namespace

void DropDsp::init_tables()
{
    // 1) Dual-rate Butterworth HPFs & Bass WSOLA filter/LUT tables
    calc_butterworth_hpf(45.0f, fs, hpf_hf_g);
    calc_butterworth_hpf(22.0f, fs, hpf_hf_b);
    calc_butterworth_hpf(45.0f, fs * 0.5f, hpf_lf_g);
    calc_butterworth_hpf(22.0f, fs * 0.5f, hpf_lf_b);
    calc_butterworth_hpf(15.0f, fs, bass_hpf_15);
    bass_lp_coeff = 1.0f - resona_expf(-kTwoPi * 550.0f / fs);
    for (uint32_t i = 0u; i < kBassFadeLen; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kBassFadeLen);
        bass_fade_lut[i] = 0.5f * (1.0f - resona_cosf(kPi * u));
    }

    // 2) 23-tap Blackman-Harris Halfband FIR odd symmetric taps (DC gain = 1.0)
    float hb_sum = 0.0f;
    for (uint32_t k = 0u; k < 6u; ++k) {
        const float d = static_cast<float>(2u * k + 1u);
        const float n = 11.0f + d;
        const float w = 0.35875f - 0.48829f * resona_cosf(kTwoPi * n / 22.0f)
                      + 0.14128f * resona_cosf(2.0f * kTwoPi * n / 22.0f)
                      - 0.01168f * resona_cosf(3.0f * kTwoPi * n / 22.0f);
        const float s = resona_sinf(0.5f * kPi * d) / (kPi * d);
        hb_h[k] = w * s;
        hb_sum += 2.0f * hb_h[k];
    }
    const float hb_scale = 0.5f / hb_sum;
    for (uint32_t k = 0u; k < 6u; ++k) hb_h[k] *= hb_scale;

    // 3) Shared cosine LUT of length kMaxN = 2048 (8 KB)
    for (uint32_t k = 0u; k < kMaxN; ++k) {
        twid_cos[k] = resona_cosf(kTwoPi * static_cast<float>(k) / static_cast<float>(kMaxN));
    }

    // 4) Palindromic Radix-(4, 4, 4, 4, 4) swap pairs for HalfN = 1024
    num_bitrev_swaps = 0u;
    for (uint32_t i = 0u; i < kMaxHalfN; ++i) {
        uint32_t r = ((i >> 0u) & 3u) << 8u;
        r |= ((i >> 2u) & 3u) << 6u;
        r |= ((i >> 4u) & 3u) << 4u;
        r |= ((i >> 6u) & 3u) << 2u;
        r |= ((i >> 8u) & 3u);
        if (i < r) {
            bitrev_swaps[num_bitrev_swaps++] = {static_cast<uint16_t>(i), static_cast<uint16_t>(r)};
        }
    }

    // 5) Analysis & synthesis windows (all initialized once)
    init_band_windows<kMaxN, kLfH, kLfM, 1536u>(wa_lf_guitar, ws_lf_guitar);
    init_band_windows<kMaxN, kLfH, kLfM, 1920u>(wa_lf_bass, ws_lf_bass);
    init_band_windows<kMaxN, kHfH, kHfM, 1792u>(wa_hf, ws_hf_guitar);
    for (uint32_t m = 0u; m < kHfM; ++m) ws_hf_bass[m] = ws_hf_guitar[m];

    // 6) 8-point Blackman-Windowed Sinc LUT (129 x 8 entries)
    for (uint32_t fi = 0u; fi <= kKernelLutN; ++fi) {
        const float f = static_cast<float>(fi) / static_cast<float>(kKernelLutN);
        float w[8];
        float wsum = 0.0f;
        for (int32_t j = 0; j < 8; ++j) {
            const float d = static_cast<float>(j - 3) - f;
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
        for (int32_t j = 0; j < 8; ++j) kernel_lut[fi][j] = w[j] * inv_sum;
    }
}

template <bool IsLf, bool IsBass>
void DropDsp::rebuild_step_lut_band()
{
    auto &band = band_state<IsLf>();
    constexpr uint32_t kSpecMax = band_spec_max<IsLf, IsBass>();
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float lut_scale = static_cast<float>(kKernelLutN);

    for (uint32_t k = 0u; k <= kSpecMax + 2u; ++k) {
        const float kf = static_cast<float>(k) * alpha;
        const int32_t m0 = static_cast<int32_t>(kf);
        const float f = kf - static_cast<float>(m0);
        uint32_t idx = static_cast<uint32_t>(f * lut_scale + 0.5f);
        if (idx > kKernelLutN) idx = kKernelLutN;
        band.lut_bin[k].m0 = static_cast<int16_t>(m0);
        band.lut_bin[k].kidx = static_cast<uint16_t>(idx);
    }
}

void DropDsp::rebuild_step_lut()
{
    if (inst_mode == MODE_BASS) {
        rebuild_step_lut_band<true, true>();
        rebuild_step_lut_band<false, true>();
    } else {
        rebuild_step_lut_band<true, false>();
        rebuild_step_lut_band<false, false>();
    }
}

template <bool IsLf>
void DropDsp::reset_band_full()
{
    auto &b = band_state<IsLf>();
    constexpr uint32_t kOlaCap = IsLf ? kLfOlaCap : kHfOlaCap;
    constexpr uint32_t kBufCap = IsLf ? kLfBufCap : kHfBufCap;

    zero_floats(b.in_ring, kMaxN);
    b.in_wr = 0u;
    zero_floats(b.ola_ring, kOlaCap);
    b.ola_rd = 0u;
    b.hop_cnt = 0u;

    zero_floats(b.spec_buf_re[0], kBufCap);
    zero_floats(b.spec_buf_im[0], kBufCap);
    zero_floats(b.spec_buf_re[1], kBufCap);
    zero_floats(b.spec_buf_im[1], kBufCap);
    zero_floats(b.mag_buf[0], kBufCap);
    zero_floats(b.mag_buf[1], kBufCap);
    zero_floats(b.synth_angle, kBufCap);

    for (uint32_t i = 0u; i < kFormantBands; ++i) b.clarity_gain_sm[i] = 1.0f;
    b.hist_idx = 0u;
    b.mode_warmup = 2u;
    b.prev_hf_flux = 0.0f;
    b.prev_total_mag = 0.0f;
    b.transient_hold = 0u;
    b.onset_cooldown = 0u;
    b.stage_max_mag = 0.0f;
    b.stage_attack = 0.0f;
    b.stage_in_transient = false;
    b.stage_klim = (inst_mode == MODE_BASS) ? band_spec_max<IsLf, true>() : band_spec_max<IsLf, false>();
    b.stage_n_peaks = 0u;
    b.stage_k0_exact = 0.0f;
}

template <bool IsLf>
void DropDsp::reset_band_fast()
{
    auto &b = band_state<IsLf>();
    constexpr uint32_t kOlaCap = IsLf ? kLfOlaCap : kHfOlaCap;

    zero_floats(b.ola_ring, kOlaCap);
    b.ola_rd = 0u;
    b.hop_cnt = 0u;
    b.stage_n_peaks = 0u;
    b.stage_max_mag = 0.0f;
    b.stage_in_transient = false;
    b.transient_hold = 0u;
    b.onset_cooldown = 0u;
    b.prev_hf_flux = 0.0f;
    b.prev_total_mag = 0.0f;
    b.mode_warmup = 2u;
    b.stage_k0_exact = 0.0f;
    b.stage_klim = (inst_mode == MODE_BASS) ? band_spec_max<IsLf, true>() : band_spec_max<IsLf, false>();
    for (uint32_t i = 0u; i < kFormantBands; ++i) b.clarity_gain_sm[i] = 1.0f;
}

void DropDsp::init(float sample_rate)
{
    fs = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    bypass_fade_step = 1.0f / (0.003f * fs);

    // HF STFT latency = (512 - 1) + 64 = 575 samp; + 22 samp HB alignment = 597 samp (12.44 ms @ 48 kHz)
    total_latency_48k = (kHfM - 1u) + 64u + kHbDelay48k;

    bypassed = false;
    inst_mode = MODE_GUITAR;
    drop_step = DROP_M3;
    clarity_pct = 65.0f;
    attack_pct = 80.0f;

    init_tables();
    update_bass_clarity_coeff();
    rebuild_step_lut();
    reset();
}

void DropDsp::update_bass_clarity_coeff()
{
    const float diff_pct = clarity_pct - 65.0f;
    const float db = clampf(diff_pct * (2.5f / 35.0f), -3.5f, 2.5f);
    calc_highshelf_biquad(2200.0f, db, 0.707f, fs, bass_pres_coeff);
}

void DropDsp::reset_bass_wsola()
{
    zero_floats(bass.ring, kBassBufSize);
    zero_floats(bass.lp_ring, kBassLpSize);
    bass.wr = 0u;
    bass.lp_wr = 0u;
    bass.lp_cnt = 0u;
    bass.xf_pos = 0u;
    bass.cooldown = 0u;
    bass.silent_cnt = 2400u;
    bass.lp_state = 0.0f;
    bass.lp_acc = 0.0f;
    bass.lag = kBassIdleLag;
    bass.lag2 = kBassIdleLag;
    bass.in_xfade = false;
    bass.warm = false;
    bass.env_fast = 0.0f;
    bass.env_slow = 0.0f;
    bass.hpf_z1 = bass.hpf_z2 = 0.0f;
    bass.pres_z1 = bass.pres_z2 = 0.0f;
}

void DropDsp::reset()
{
    bypass_fade = bypassed ? 0.0f : 1.0f;
    zero_floats(dry_ring, kMaxDryCap);
    dry_wr = 0u;

    hpf_hf_z1 = 0.0f;
    hpf_hf_z2 = 0.0f;
    hpf_lf_z1 = 0.0f;
    hpf_lf_z2 = 0.0f;

    zero_floats(hb_down_ring, 32u);
    hb_down_wr = 0u;
    zero_floats(hb_up_ring, 32u);
    hb_up_wr = 0u;
    hb_phase = 0u;
    lf_odd_hold = 0.0f;

    zero_floats(hf_del_ring, 32u);
    hf_del_wr = 0u;

    reset_band_full<true>();
    reset_band_full<false>();
    reset_bass_wsola();
}

void DropDsp::reset_for_mode_switch()
{
    bypass_fade = 0.0f;  // 3 ms click-free fade-in
    zero_floats(hb_down_ring, 32u);
    hb_down_wr = 0u;
    zero_floats(hb_up_ring, 32u);
    hb_up_wr = 0u;
    hb_phase = 0u;
    lf_odd_hold = 0.0f;
    zero_floats(hf_del_ring, 32u);
    hf_del_wr = 0u;

    reset_band_fast<true>();
    reset_band_fast<false>();
    reset_bass_wsola();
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
            update_bass_clarity_coeff();
            break;
        case P_ATTACK:
            attack_pct = clampf(value, 0.0f, 100.0f);
            break;
        case P_MODE: {
            const uint32_t next_mode = (value >= 0.5f) ? MODE_BASS : MODE_GUITAR;
            if (next_mode != inst_mode) {
                inst_mode = next_mode;
                reset_for_mode_switch();
                rebuild_step_lut();
            }
            break;
        }
        default:
            break;
    }
}

template <bool Inverse>
ITG_HOT_OPT void DropDsp::fft_complex_1024(float *re, float *im) const
{
    radix4_4_16_fused_stage(re, im, kMaxHalfN, Inverse);
    radix4_stage_inlined<Inverse>(re, im, kMaxHalfN, twid_cos, 64u);
    radix4_stage_inlined<Inverse>(re, im, kMaxHalfN, twid_cos, 256u);
    radix4_stage_inlined<Inverse>(re, im, kMaxHalfN, twid_cos, 1024u);
}

template <bool IsLf>
ITG_HOT_OPT void DropDsp::run_stage0_fft()
{
    constexpr uint32_t N = kMaxN;
    constexpr uint32_t kHalfN = kMaxHalfN;
    constexpr uint32_t M = IsLf ? kLfM : kHfM;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t nc = N - kWaTail;
    constexpr uint32_t mask = N - 1u;
    constexpr uint32_t kSplitT = kWaTail >> 1u;

    const auto &b = band_state<IsLf>();
    const float *wa = active_wa<IsLf>();
    const SwapPair *swaps = bitrev_swaps;
    const uint32_t n_swaps = num_bitrev_swaps;

    for (uint32_t t = 0u; t < kSplitT; ++t) {
        const uint32_t n0 = nc + (t << 1u);
        const uint32_t n1 = n0 + 1u;
        out_re[t] = b.in_ring[(b.in_wr + n0) & mask] * wa[n0];
        out_im[t] = b.in_ring[(b.in_wr + n1) & mask] * wa[n1];
    }
    for (uint32_t t = kSplitT; t < kHalfN; ++t) {
        const uint32_t n0 = (t - kSplitT) << 1u;
        const uint32_t n1 = n0 + 1u;
        out_re[t] = b.in_ring[(b.in_wr + n0) & mask] * wa[n0];
        out_im[t] = b.in_ring[(b.in_wr + n1) & mask] * wa[n1];
    }
    for (uint32_t s = 0u; s < n_swaps; ++s) {
        const uint32_t i = swaps[s].a;
        const uint32_t j = swaps[s].b;
        const float tr = out_re[i]; out_re[i] = out_re[j]; out_re[j] = tr;
        const float ti = out_im[i]; out_im[i] = out_im[j]; out_im[j] = ti;
    }

    fft_complex_1024<false>(out_re, out_im);
}

template <bool IsLf, bool IsBass>
ITG_HOT_OPT void DropDsp::run_stage1_peaks()
{
    constexpr uint32_t N = kMaxN;
    constexpr uint32_t kHalfN = kMaxHalfN;
    constexpr uint32_t H = IsLf ? kLfH : kHfH;
    constexpr uint32_t kSpecMax = band_spec_max<IsLf, IsBass>();
    constexpr uint32_t kOutZeroLen = band_out_zero_len<IsLf, IsBass>();
    constexpr uint32_t k_lim = kSpecMax;
    constexpr uint32_t kMinBin = IsLf ? 2u : 12u;
    constexpr uint32_t kHfBinStart = IsLf ? 9999u : 32u;  // >= 750 Hz in HF band
    constexpr uint32_t kTransientHoldHops = 2u;
    constexpr uint32_t kOnsetCooldownHops = 18u;
    constexpr float kFluxAlpha = 0.16f;
    constexpr float kTotMagAlpha = 0.25f;

    auto &b = band_state<IsLf>();
    b.hist_idx ^= 1u;
    const uint32_t cur = b.hist_idx;
    const uint32_t prv = b.hist_idx ^ 1u;
    float *spec_re = b.spec_buf_re[cur];
    float *spec_im = b.spec_buf_im[cur];
    const float *prev_spec_re = b.spec_buf_re[prv];
    const float *prev_spec_im = b.spec_buf_im[prv];
    float *mag = b.mag_buf[cur];
    const float *prev_mag = b.mag_buf[prv];

    const bool warming_up = (b.mode_warmup > 0u);
    float max_mag = 0.0f;
    float hf_flux = 0.0f;
    float hf_mag_sum = 0.0f;
    float total_mag = 0.0f;
    mag[0] = 0.0f;
    mag[1] = 0.0f;

    // 1. Fused Real-FFT spectrum unpack + magnitude & HF spectral flux scan
    {
        constexpr uint32_t mid = kHalfN >> 1u;  // 512
        const float z0r = out_re[0], z0i = out_im[0];
        spec_re[0] = z0r + z0i;
        spec_im[0] = 0.0f;
        if constexpr (kOutZeroLen >= mid) {
            spec_re[mid] = out_re[mid];
            spec_im[mid] = -out_im[mid];
        }

#if ITG_DROP_BENCH_PASSTHROUGH
        out_re[0] = spec_re[0];
        out_im[0] = 0.0f;
        out_im[mid] = -out_im[mid];
#endif

        if constexpr (kOutZeroLen <= mid) {
#if !ITG_DROP_BENCH_PASSTHROUGH
            if constexpr (k_lim >= mid) {
                const float mm = fast_hypot_l1(spec_re[mid], spec_im[mid]);
                mag[mid] = mm;
                total_mag += mm;
                if (mm > max_mag) max_mag = mm;
                if constexpr (mid >= kHfBinStart) {
                    hf_mag_sum += mm;
                    if (!warming_up) {
                        const float diff = mm - prev_mag[mid];
                        if (diff > 0.0f) hf_flux += diff;
                    }
                }
            }
#endif
            for (uint32_t k = 1u; k < kOutZeroLen; ++k) {
                const uint32_t nk = kHalfN - k;
                const float ar = out_re[k], ai = out_im[k];
                const float br = out_re[nk], bi = -out_im[nk];
                const float er = 0.5f * (ar + br);
                const float ei = 0.5f * (ai + bi);
                const float or_ = 0.5f * (ai - bi);
                const float oi  = 0.5f * (br - ar);

                const float wc = twid_cos[k];
                const float ws_ = -twid_sin_at(twid_cos, k);
                const float tr = wc * or_ - ws_ * oi;
                const float ti = wc * oi  + ws_ * or_;

                const float rk = er + tr;
                const float ik = ei + ti;
                spec_re[k] = rk;
                spec_im[k] = ik;
#if !ITG_DROP_BENCH_PASSTHROUGH
                if (k >= 2u && k <= k_lim + 2u) {
                    const float m = fast_hypot_l1(rk, ik);
                    mag[k] = m;
                    total_mag += m;
                    if (m > max_mag) max_mag = m;
                    if (k >= kHfBinStart) {
                        hf_mag_sum += m;
                        if (!warming_up) {
                            const float diff = m - prev_mag[k];
                            if (diff > 0.0f) hf_flux += diff;
                        }
                    }
                }
#endif
            }
            // Note: k == mid handled above when k_lim >= mid; clear unused [mid+1..k_lim+2]
            if constexpr (k_lim + 2u > mid) {
                for (uint32_t k = mid + 1u; k <= k_lim + 2u; ++k) mag[k] = 0.0f;
            }
        }
    }

#if !ITG_DROP_BENCH_PASSTHROUGH
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float attack = attack_pct * 0.01f;

    // 2. Strict onset/transient detector (HF band @ 48 kHz)
    bool onset_trig = false;
    if (b.onset_cooldown > 0u) --b.onset_cooldown;
    if constexpr (!IsLf) {
        if (!warming_up && attack > 0.01f && b.onset_cooldown == 0u &&
            total_mag > b.prev_total_mag * 1.12f &&
            hf_flux > 2.60f * b.prev_hf_flux && hf_flux > 0.25f * hf_mag_sum &&
            hf_flux > 2.0f && max_mag > 0.35f) {
            onset_trig = true;
            b.transient_hold = kTransientHoldHops;
            b.onset_cooldown = kOnsetCooldownHops;
        }
    }
    if (warming_up) {
        b.prev_hf_flux = 0.0f;
        b.prev_total_mag = total_mag;
    } else {
        b.prev_hf_flux += (hf_flux - b.prev_hf_flux) * kFluxAlpha;
        b.prev_total_mag += (total_mag - b.prev_total_mag) * kTotMagAlpha;
    }
    const bool in_transient = (b.transient_hold > 0u);
    if (b.transient_hold > 0u) --b.transient_hold;

    // 3. Peak extraction (LF uses 11.72 Hz/bin scale, HF uses 23.44 Hz/bin scale)
    constexpr uint32_t kModeMaxPeaks = IsLf ? 24u : (IsBass ? 40u : 56u);
    constexpr float kRelFloorRatio = IsBass ? 5e-3f : 3e-3f;
    constexpr uint32_t kMergeMinK = IsLf ? (IsBass ? 30u : 52u) : (IsBass ? 15u : 26u);
    uint16_t peaks[kMaxPeaks];
    uint32_t n_peaks = 0u;
    const float rel_floor = max_mag * kRelFloorRatio;
    const float peak_floor = (rel_floor > 2e-3f) ? rel_floor : 2e-3f;
    for (uint32_t k = kMinBin; k < k_lim; ++k) {
        const float m = mag[k];
        if (m > peak_floor && m >= mag[k - 1u] && m >= mag[k + 1u]) {
            while (n_peaks > 0u && (k - peaks[n_peaks - 1u]) <= 4u && mag[peaks[n_peaks - 1u]] < 0.20f * m) {
                --n_peaks;
            }
            if (n_peaks > 0u && (k - peaks[n_peaks - 1u]) <= 4u && m < 0.20f * mag[peaks[n_peaks - 1u]]) {
                continue;
            }
            if (n_peaks > 0u && k >= kMergeMinK) {
                const uint32_t prev_k = peaks[n_peaks - 1u];
                if (k - prev_k <= 6u) {
                    float vmin = m;
                    for (uint32_t r = prev_k + 1u; r < k; ++r) {
                        if (mag[r] < vmin) vmin = mag[r];
                    }
                    const float m_low = (mag[prev_k] < m) ? mag[prev_k] : m;
                    if (vmin > 0.45f * m_low) {
                        if (m > mag[prev_k]) peaks[n_peaks - 1u] = static_cast<uint16_t>(k);
                        continue;
                    }
                }
            }
            if (n_peaks < kModeMaxPeaks) {
                peaks[n_peaks++] = static_cast<uint16_t>(k);
            }
        }
    }

    // 4a. Precision Sub-Bin + Same-Bin Phase Lock & [p-1..p+1] Phase Propagation
    b.stage_n_peaks = 0u;
    if (n_peaks > 0u && max_mag > 1e-4f) {
        constexpr float nom_scale = kTwoPi * static_cast<float>(H) / static_cast<float>(N);
        constexpr uint32_t kTightSpacing = IsLf ? 14u : 5u;
        uint32_t prev_b_end = kMinBin;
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

            const float ml = mag[p - 1u], mc = mag[p], mr = mag[p + 1u];
            const float denom = ml - 2.0f * mc + mr;
            const float delta_p = (absf(denom) > 1e-6f) ? clampf(0.5f * (ml - mr) / denom, -0.5f, 0.5f) : 0.0f;
            const float k_exact = static_cast<float>(p) + delta_p;

            if constexpr (IsLf) {
                const bool use_skirt = (n_peaks == 1u) || (peaks[0] >= 13u);
                if (pi == 0u) b.stage_k0_exact = use_skirt ? k_exact : 0.0f;
                const uint32_t low_margin = use_skirt ? 10u : 3u;
                if (pi == 0u && p > low_margin + 2u && roi_s < p - low_margin) {
                    roi_s = p - low_margin;
                }
            } else {
                if (pi == 0u) b.stage_k0_exact = 0.0f;
            }
            if (pi > 0u && (p - peaks[pi - 1u]) <= kTightSpacing) {
                if (p > 1u && roi_s < p - 1u) roi_s = p - 1u;
            }
            if (pi + 1u < n_peaks && (peaks[pi + 1u] - p) <= kTightSpacing) {
                if (roi_e > p + 2u) roi_e = p + 2u;
            }
            b.stage_roi_s[pi] = static_cast<uint16_t>(roi_s);
            b.stage_roi_e[pi] = static_cast<uint16_t>(roi_e);

            const float cur_re = spec_re[p];
            const float cur_im = spec_im[p];
            const float theta_cur = fast_atan2f(cur_im, cur_re);
            float psi = theta_cur;
            if (!warming_up) {
                const float pr = prev_spec_re[p];
                const float pii = prev_spec_im[p];
                const float zr = cur_re * pr + cur_im * pii;
                const float zi = cur_im * pr - cur_re * pii;

                const float nom_p = k_exact * nom_scale;
                const float dphi = fast_atan2f(zi, zr);
                const float dev = wrap_pi(dphi - nom_p);
                const float true_adv = nom_p + dev;

                psi = wrap_pi(b.synth_angle[p] + alpha * true_adv);
                if constexpr (!IsLf) {
                    if (onset_trig && p >= kHfBinStart && attack > 0.01f) {
                        psi = wrap_pi(psi + attack * wrap_pi(theta_cur - psi));
                    }
                }
            }

            const float rot_ang = wrap_pi(psi - theta_cur);
            next_psi[pi] = psi;
            next_rot_ang[pi] = rot_ang;
            lut_sincos(rot_ang, twid_cos, b.stage_rot_re[pi], b.stage_rot_im[pi]);
        }

        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = peaks[pi];
            const float rot_ang = next_rot_ang[pi];
            const uint32_t roi_s = b.stage_roi_s[pi];
            const uint32_t roi_e = b.stage_roi_e[pi];
            const float side_floor = mag[p] * 0.15f;

            b.synth_angle[p] = next_psi[pi];
            if (p > 2u && p - 1u >= roi_s && mag[p - 1u] >= side_floor) {
                b.synth_angle[p - 1u] = wrap_pi(fast_atan2f(spec_im[p - 1u], spec_re[p - 1u]) + rot_ang);
            }
            if (p + 1u < roi_e && mag[p + 1u] >= side_floor) {
                b.synth_angle[p + 1u] = wrap_pi(fast_atan2f(spec_im[p + 1u], spec_re[p + 1u]) + rot_ang);
            }
        }
        b.stage_n_peaks = n_peaks;
    } else {
        for (uint32_t k = 0u; k <= k_lim + 2u; ++k) b.synth_angle[k] = 0.0f;
    }

    if (warming_up) --b.mode_warmup;
    b.stage_max_mag = max_mag;
    b.stage_attack = attack;
    b.stage_in_transient = in_transient;
    b.stage_klim = k_lim;
#endif
}

template <bool IsLf, bool IsBass>
ITG_HOT_OPT void DropDsp::run_stage2_scatter()
{
#if !ITG_DROP_BENCH_PASSTHROUGH
    constexpr uint32_t kHalfN = kMaxHalfN;
    constexpr uint32_t kOutZeroLen = band_out_zero_len<IsLf, IsBass>();
    constexpr uint32_t kClarityScale = IsLf ? 2u : 1u;
    constexpr float kClaritySmooth = 0.14f;

    auto &b = band_state<IsLf>();
    const uint32_t cur = b.hist_idx;
    const float *spec_re = b.spec_buf_re[cur];
    const float *spec_im = b.spec_buf_im[cur];
    const float *mag = b.mag_buf[cur];
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float clarity = clarity_pct * 0.01f;
    const float max_mag = b.stage_max_mag;
    const float attack = b.stage_attack;
    const bool in_transient = b.stage_in_transient;
    const uint32_t k_lim = b.stage_klim;

    constexpr uint32_t kMid = kHalfN >> 1u;
    constexpr uint32_t kClearLen = (kOutZeroLen <= kMid) ? (kHalfN - kOutZeroLen + 1u) : kOutZeroLen;
    for (uint32_t k = 0u; k < kClearLen; ++k) {
        out_re[k] = 0.0f;
        out_im[k] = 0.0f;
    }

    if (b.stage_n_peaks > 0u && max_mag > 1e-4f) {
        const float rel_skip = max_mag * 2e-5f;
        const float bin_skip = (rel_skip > 5e-4f) ? rel_skip : 5e-4f;
        const bool apply_skirt0 = IsLf && (b.stage_k0_exact > 0.0f);
        const float skirt_lo = b.stage_k0_exact - 9.0f;
        const float skirt_hi = b.stage_k0_exact - 3.0f;
        for (uint32_t pi = 0u; pi < b.stage_n_peaks; ++pi) {
            const uint32_t roi_s = b.stage_roi_s[pi];
            const uint32_t roi_e = b.stage_roi_e[pi];
            const float rot_re = b.stage_rot_re[pi];
            const float rot_im = b.stage_rot_im[pi];
            for (uint32_t k = roi_s; k < roi_e; ++k) {
                if constexpr (IsLf) {
                    if (k >= kXoLfEnd) continue;
                } else {
                    if (k < kXoHfStart) continue;
                }
                if (mag[k] < bin_skip) continue;
                float xkr = spec_re[k];
                float xki = spec_im[k];
                if constexpr (IsLf) {
                    if (pi == 0u && apply_skirt0) {
                        const float fk = static_cast<float>(k);
                        if (fk <= skirt_lo) continue;
                        if (fk < skirt_hi) {
                            const float u = (fk - skirt_lo) * (1.0f / 6.0f);
                            const float w_sk = u * u * (3.0f - 2.0f * u);
                            xkr *= w_sk;
                            xki *= w_sk;
                        }
                    }
                }
                const float yr = xkr * rot_re - xki * rot_im;
                const float yi = xkr * rot_im + xki * rot_re;

                const SincBin sb = b.lut_bin[k];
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

    // 5. Continuous 32-band Smooth Formant Envelope (CLARITY), crossover-safe per band
    if (clarity > 0.01f && max_mag > 1e-4f) {
        float env_in[kFormantBands];
        float env_out[kFormantBands];
        for (uint32_t bd = 0u; bd < kFormantBands; ++bd) {
            const uint32_t b0 = static_cast<uint32_t>(kClarityEdges[bd]) * kClarityScale;
            const uint32_t b1 = static_cast<uint32_t>(kClarityEdges[bd + 1u]) * kClarityScale;
            float isum = 0.0f, osum = 0.0f;
            uint32_t cnt = 0u;
            for (uint32_t k = b0; k < b1; ++k) {
                if constexpr (IsLf) {
                    if (k >= kXoLfEnd) continue;
                } else {
                    if (k < kXoHfStart) continue;
                }
                isum += mag[k];
                osum += fast_hypot_l1(out_re[k], out_im[k]);
                ++cnt;
            }
            const float inv_len = (cnt > 0u) ? (1.0f / static_cast<float>(cnt)) : 1.0f;
            env_in[bd] = isum * inv_len;
            env_out[bd] = osum * inv_len;
        }
        smooth_band_env(env_in, kFormantBands);
        smooth_band_env(env_out, kFormantBands);

        const float shift_depth = clampf((1.0f - alpha) * 2.0f, 0.0f, 1.0f);
        const float noise_gate = max_mag * 0.012f + 1e-4f;
        const float gamma_base = clarity * 0.85f;
        for (uint32_t bd = 0u; bd < kFormantBands; ++bd) {
            float band_weight = 1.0f;
            if (bd < 6u) band_weight = 0.35f + 0.11f * static_cast<float>(bd);

            float g = 1.0f;
            bool allow_clarity = true;
            if constexpr (IsLf) {
                allow_clarity = (static_cast<uint32_t>(kClarityEdges[bd + 1u]) * kClarityScale <= kXoLfEnd);
            } else {
                allow_clarity = (static_cast<uint32_t>(kClarityEdges[bd]) * kClarityScale >= kXoHfStart);
            }
            if (allow_clarity && env_in[bd] > noise_gate && env_out[bd] > noise_gate) {
                float ratio = (env_in[bd] + noise_gate) / (env_out[bd] + noise_gate);
                ratio = clampf(ratio, 0.45f, 2.25f);
                g = 1.0f + (gamma_base * band_weight) * (ratio - 1.0f);
            }
            if (bd >= 12u && bd <= 24u) {
                if constexpr (!IsLf) {
                    g *= (1.0f + clarity * shift_depth * 0.24f);
                }
            }
            g = clampf(g, 0.45f, 2.30f);
            b.clarity_gain_sm[bd] += (g - b.clarity_gain_sm[bd]) * kClaritySmooth;
        }

        constexpr uint32_t c_first = static_cast<uint32_t>(kClarityCenters[0]) * kClarityScale;
        const uint32_t low_lim = (kOutZeroLen < c_first) ? kOutZeroLen : c_first;
        for (uint32_t k = 2u; k < low_lim; ++k) {
            out_re[k] *= b.clarity_gain_sm[0];
            out_im[k] *= b.clarity_gain_sm[0];
        }
        for (uint32_t bd = 0u; bd + 1u < kFormantBands; ++bd) {
            const uint32_t c0 = static_cast<uint32_t>(kClarityCenters[bd]) * kClarityScale;
            const uint32_t c1 = static_cast<uint32_t>(kClarityCenters[bd + 1u]) * kClarityScale;
            if (c0 >= kOutZeroLen) break;
            const float g0 = b.clarity_gain_sm[bd];
            const float g1 = b.clarity_gain_sm[bd + 1u];
            if (c1 > c0) {
                const float dg = (g1 - g0) / static_cast<float>(c1 - c0);
                float gk = g0;
                const uint32_t kend = (c1 < kOutZeroLen) ? c1 : kOutZeroLen;
                for (uint32_t k = c0; k < kend; ++k) {
                    out_re[k] *= gk;
                    out_im[k] *= gk;
                    gk += dg;
                }
            }
        }
        constexpr uint32_t c_last = static_cast<uint32_t>(kClarityCenters[kFormantBands - 1u]) * kClarityScale;
        if constexpr (kOutZeroLen > c_last) {
            const float g_hi = b.clarity_gain_sm[kFormantBands - 1u];
            for (uint32_t k = c_last; k < kOutZeroLen; ++k) {
                out_re[k] *= g_hi;
                out_im[k] *= g_hi;
            }
        }
    }

    // 6. Unpitched attack transient HF preservation (>= ~3 kHz in HF band)
    if constexpr (!IsLf) {
        if (in_transient && attack > 0.01f) {
            const float hf_blend = attack * 0.14f;
            constexpr uint32_t kTransBinStart = 128u;
            for (uint32_t k = kTransBinStart; k < k_lim; ++k) {
                out_re[k] += spec_re[k] * hf_blend;
                out_im[k] += spec_im[k] * hf_blend;
            }
        }
    }

    out_re[0] = 0.0f; out_im[0] = 0.0f;
    out_re[1] = 0.0f; out_im[1] = 0.0f;
#endif
}

template <bool IsLf, bool IsBass>
ITG_HOT_OPT void DropDsp::run_stage3_ifft_ola()
{
    constexpr uint32_t kHalfN = kMaxHalfN;
    constexpr uint32_t M = IsLf ? kLfM : kHfM;
    constexpr uint32_t kOlaCap = IsLf ? kLfOlaCap : kHfOlaCap;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t kOutZeroLen = band_out_zero_len<IsLf, IsBass>();

    auto &b = band_state<IsLf>();
    const float *ws = mode_ws<IsLf, IsBass>();
    const SwapPair *swaps = bitrev_swaps;
    const uint32_t n_swaps = num_bitrev_swaps;

    {
        constexpr uint32_t mid = kHalfN >> 1u;  // 512
        const float y0 = out_re[0];
        out_re[0] = 0.5f * y0;
        out_im[0] = 0.5f * y0;
        out_im[mid] = -out_im[mid];

        if constexpr (kOutZeroLen <= mid) {
            out_re[mid] = 0.0f;
            out_im[mid] = 0.0f;
            for (uint32_t k = 1u; k < kOutZeroLen; ++k) {
                const uint32_t nk = kHalfN - k;
                const float ykr = out_re[k], yki = out_im[k];
                const float er = 0.5f * ykr;
                const float ei = 0.5f * yki;

                const float wc = twid_cos[k];
                const float ws_ = twid_sin_at(twid_cos, k);
                const float or_ = wc * er - ws_ * ei;
                const float oi  = wc * ei + ws_ * er;

                out_re[k]  = er - oi;
                out_im[k]  = ei + or_;
                out_re[nk] = er + oi;
                out_im[nk] = -ei + or_;
            }
        }

        for (uint32_t s = 0u; s < n_swaps; ++s) {
            const uint32_t i = swaps[s].a;
            const uint32_t j = swaps[s].b;
            const float tr = out_re[i]; out_re[i] = out_re[j]; out_re[j] = tr;
            const float ti = out_im[i]; out_im[i] = out_im[j]; out_im[j] = ti;
        }

        fft_complex_1024<true>(out_re, out_im);
    }

    constexpr uint32_t ola_mask = kOlaCap - 1u;
    constexpr uint32_t kOlaHead = M - kWaTail;
    constexpr uint32_t kHalfTailBase = kHalfN - (kWaTail >> 1u);
    for (uint32_t p = 0u; p < (kWaTail >> 1u); ++p) {
        const uint32_t m = p << 1u;
        const uint32_t idx = kHalfTailBase + p;
        const uint32_t dst0 = (b.ola_rd + m) & ola_mask;
        const uint32_t dst1 = (dst0 + 1u) & ola_mask;
        b.ola_ring[dst0] += out_re[idx] * ws[m];
        b.ola_ring[dst1] += out_im[idx] * ws[m + 1u];
    }
    for (uint32_t p = 0u; p < (kOlaHead >> 1u); ++p) {
        const uint32_t m = kWaTail + (p << 1u);
        const uint32_t dst0 = (b.ola_rd + m) & ola_mask;
        const uint32_t dst1 = (dst0 + 1u) & ola_mask;
        b.ola_ring[dst0] += out_re[p] * ws[m];
        b.ola_ring[dst1] += out_im[p] * ws[m + 1u];
    }
}

template <bool IsLf, bool IsBass>
void DropDsp::run_main_stage0()
{
    run_stage0_fft<IsLf>();
    run_stage1_peaks<IsLf, IsBass>();
}

template <bool IsLf, bool IsBass>
void DropDsp::run_main_stage1()
{
    run_stage2_scatter<IsLf, IsBass>();
    run_stage3_ifft_ola<IsLf, IsBass>();
}

template <bool IsBass>
void DropDsp::process_mode(const float *in, float *out, uint32_t frames)
{
    constexpr uint32_t in_mask = kMaxN - 1u;
    constexpr uint32_t lf_ola_mask = kLfOlaCap - 1u;
    constexpr uint32_t hf_ola_mask = kHfOlaCap - 1u;
    constexpr uint32_t dry_mask = kMaxDryCap - 1u;

    const uint32_t dry_comp_delay = total_latency_48k;
    const bool mix_dry = (drop_step == DROP_OD);

    const float *hhf = IsBass ? hpf_hf_b : hpf_hf_g;
    const float *hlf = IsBass ? hpf_lf_b : hpf_lf_g;

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || absf(x) > 1e6f) x = 0.0f;

        dry_ring[dry_wr] = x;
        const float x_delayed = dry_ring[(dry_wr + kMaxDryCap - dry_comp_delay) & dry_mask];
        dry_wr = (dry_wr + 1u) & dry_mask;

        const float bp_tgt = bypassed ? 0.0f : 1.0f;
        if (bypass_fade < bp_tgt) {
            bypass_fade += bypass_fade_step;
            if (bypass_fade > bp_tgt) bypass_fade = bp_tgt;
        } else if (bypass_fade > bp_tgt) {
            bypass_fade -= bypass_fade_step;
            if (bypass_fade < bp_tgt) bypass_fade = bp_tgt;
        }

        // 1. LF Band (< 375 Hz): 2x Halfband downsample -> 24 kHz HPF & N=2048 PV -> Halfband upsample
        hb_down_ring[hb_down_wr & 31u] = x;
        ++hb_down_wr;

        float lf_out;
        if (hb_phase == 0u) {
            lf_out = lf_odd_hold;
            hb_phase = 1u;
        } else {
            hb_phase = 0u;
            const uint32_t c = hb_down_wr - 12u;
            float x24 = 0.5f * hb_down_ring[c & 31u];
            for (uint32_t k = 0u; k < 6u; ++k) {
                const uint32_t d = (k << 1u) + 1u;
                x24 += hb_h[k] * (hb_down_ring[(c - d) & 31u] + hb_down_ring[(c + d) & 31u]);
            }

            const float y_hp_lf = hlf[0] * x24 + hpf_lf_z1;
            const float z1_lf = hlf[1] * x24 - hlf[3] * y_hp_lf + hpf_lf_z2;
            const float z2_lf = hlf[2] * x24 - hlf[4] * y_hp_lf;
            hpf_lf_z1 = (absf(z1_lf) < 1e-20f) ? 0.0f : z1_lf;
            hpf_lf_z2 = (absf(z2_lf) < 1e-20f) ? 0.0f : z2_lf;

            lf.in_ring[lf.in_wr] = y_hp_lf;
            lf.in_wr = (lf.in_wr + 1u) & in_mask;
            ++lf.hop_cnt;
            if (lf.hop_cnt == (kLfH >> 1u)) {
                run_main_stage0<true, IsBass>();
            } else if (lf.hop_cnt >= kLfH) {
                lf.hop_cnt = 0u;
                run_main_stage1<true, IsBass>();
            }
            const float y24 = lf.ola_ring[lf.ola_rd];
            lf.ola_ring[lf.ola_rd] = 0.0f;
            lf.ola_rd = (lf.ola_rd + 1u) & lf_ola_mask;

            hb_up_ring[hb_up_wr & 31u] = y24;
            ++hb_up_wr;
            const uint32_t cu = hb_up_wr - 1u;
            float acc = 0.0f;
            for (uint32_t k = 0u; k < 6u; ++k) {
                acc += 2.0f * hb_h[k] * (hb_up_ring[(cu - 5u + k) & 31u] + hb_up_ring[(cu - 6u - k) & 31u]);
            }
            lf_out = hb_up_ring[(cu - 6u) & 31u];
            lf_odd_hold = acc;
        }

        // 2. HF Band (>= 375 Hz): 48 kHz HPF & N=2048 PV + 22-sample alignment delay
        const float y_hp_hf = hhf[0] * x + hpf_hf_z1;
        const float z1_hf = hhf[1] * x - hhf[3] * y_hp_hf + hpf_hf_z2;
        const float z2_hf = hhf[2] * x - hhf[4] * y_hp_hf;
        hpf_hf_z1 = (absf(z1_hf) < 1e-20f) ? 0.0f : z1_hf;
        hpf_hf_z2 = (absf(z2_hf) < 1e-20f) ? 0.0f : z2_hf;

        hf.in_ring[hf.in_wr] = y_hp_hf;
        hf.in_wr = (hf.in_wr + 1u) & in_mask;
        ++hf.hop_cnt;
        if (hf.hop_cnt == (kHfH >> 1u)) {
            run_main_stage0<false, IsBass>();
        } else if (hf.hop_cnt >= kHfH) {
            hf.hop_cnt = 0u;
            run_main_stage1<false, IsBass>();
        }
        const float wet_hf = hf.ola_ring[hf.ola_rd];
        hf.ola_ring[hf.ola_rd] = 0.0f;
        hf.ola_rd = (hf.ola_rd + 1u) & hf_ola_mask;

        hf_del_ring[hf_del_wr & 31u] = wet_hf;
        const float hf_out = hf_del_ring[(hf_del_wr - kHbDelay48k) & 31u];
        ++hf_del_wr;

        // 3. Band sum, optional O+D dry blend, and clickless bypass crossfade
        const float wet_48k = lf_out + hf_out;
        const float active_out = mix_dry ? (0.58f * x_delayed + 0.68f * wet_48k) : wet_48k;
        float y = x * (1.0f - bypass_fade) + active_out * bypass_fade;
        if (!(y == y) || absf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}

ITG_HOT_OPT uint32_t DropDsp::bass_find_best_jump(uint32_t pos1_abs, float cur_lag, bool force, bool &corr_ok) const
{
    constexpr uint32_t kWinLp = 96u;  // 96 * 8 = 768 samples (16.0 ms) prevents B0/E1 half-period lock
    constexpr uint32_t kTapsLp = 48u; // Stride-2 subsampling of 550 Hz LP stream (6 kHz -> 3 kHz effective)
    const uint32_t min_j_lp = 25u;    // 200 samples (~240 Hz max fundamental)
    const uint32_t d_int = static_cast<uint32_t>(cur_lag);
    if (cur_lag <= 32.0f) {
        corr_ok = false;
        return 0u;
    }
    const uint32_t max_j_48k = static_cast<uint32_t>(cur_lag - 24.0f);
    const uint32_t max_j_lp = max_j_48k / kBassDecim;
    if (max_j_lp <= min_j_lp + 2u) {
        corr_ok = false;
        return force ? max_j_48k : 0u;
    }

    const uint32_t lag_lp = d_int / kBassDecim;
    const uint32_t p1_lp = (bass.lp_wr + kBassLpSize - (lag_lp & kBassLpMask)) & kBassLpMask;
    float tmpl[kTapsLp];
    float t_en = 0.0f;
    for (uint32_t t = 0u; t < kTapsLp; ++t) {
        const float v = bass.lp_ring[(p1_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
        tmpl[t] = v;
        t_en += v * v;
    }
    if (t_en < 1e-8f) {
        corr_ok = true;
        return (cur_lag > kBassIdleLag + 16.0f) ? static_cast<uint32_t>(cur_lag - kBassIdleLag) : 0u;
    }

    // Division-free stride-2 coarse search via cross-multiplication (dot^2 * best_den > best_num * cen)
    uint32_t best_j_lp = min_j_lp;
    float best_num = 0.0f;
    float best_den = 1.0f;
    bool has_any = false;
    bool has_pos = false;
    for (uint32_t j_lp = min_j_lp; j_lp <= max_j_lp; j_lp += 2u) {
        const uint32_t p2_lp = (p1_lp + j_lp) & kBassLpMask;
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kTapsLp; ++t) {
            const float v = bass.lp_ring[(p2_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
            dot += tmpl[t] * v;
            c_en += v * v;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!has_pos || (d2 * best_den > best_num * c_en)) {
                has_pos = true;
                has_any = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = j_lp;
            }
        } else if (!has_pos) {
            const float d2 = -(dot * dot);
            if (!has_any || (d2 * best_den > best_num * c_en)) {
                has_any = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = j_lp;
            }
        }
    }
    // Check +/- 1 LP neighbor around best coarse candidate
    for (int32_t djl = -1; djl <= 1; djl += 2) {
        const int32_t j_lp = static_cast<int32_t>(best_j_lp) + djl;
        if (j_lp < static_cast<int32_t>(min_j_lp) || j_lp > static_cast<int32_t>(max_j_lp)) continue;
        const uint32_t p2_lp = (p1_lp + static_cast<uint32_t>(j_lp)) & kBassLpMask;
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kTapsLp; ++t) {
            const float v = bass.lp_ring[(p2_lp + kBassLpSize - kWinLp + 1u + t * 2u) & kBassLpMask];
            dot += tmpl[t] * v;
            c_en += v * v;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!has_pos || (d2 * best_den > best_num * c_en)) {
                has_pos = true;
                best_num = d2;
                best_den = c_en;
                best_j_lp = static_cast<uint32_t>(j_lp);
            }
        }
    }
    // 0.93^2 = 0.8649 (sqrtf/fdiv-free cosine check on 16 ms LP template)
    if (!force && (!has_pos || (best_num < 0.8649f * t_en * best_den))) {
        corr_ok = false;
        return 0u;
    }

    // 48 kHz +/- 8 sample fine alignment (32-tap stride 2, zero division)
    const int32_t center_j = static_cast<int32_t>(best_j_lp * kBassDecim);
    const int32_t min_j = 180;
    const int32_t max_j = static_cast<int32_t>(max_j_48k);
    int32_t best_j = (center_j < min_j) ? min_j : ((center_j > max_j) ? max_j : center_j);
    float f_num = -1.0f;
    float f_den = 1.0f;
    bool f_pos = false;
    constexpr uint32_t kFineTaps = 32u;
    float fine_tmpl[kFineTaps];
    for (uint32_t t = 0u; t < kFineTaps; ++t) {
        fine_tmpl[t] = bass.ring[(pos1_abs + kBassBufSize - 64u + 1u + t * 2u) & kBassBufMask];
    }
    for (int32_t off = -8; off <= 8; ++off) {
        const int32_t j = center_j + off;
        if (j < min_j || j > max_j) continue;
        const uint32_t p2 = pos1_abs + static_cast<uint32_t>(j);
        float dot = 0.0f;
        float c_en = 1e-9f;
        for (uint32_t t = 0u; t < kFineTaps; ++t) {
            const float vc = bass.ring[(p2 + kBassBufSize - 64u + 1u + t * 2u) & kBassBufMask];
            dot += fine_tmpl[t] * vc;
            c_en += vc * vc;
        }
        if (dot >= 0.0f) {
            const float d2 = dot * dot;
            if (!f_pos || (d2 * f_den > f_num * c_en)) {
                f_pos = true;
                f_num = d2;
                f_den = c_en;
                best_j = j;
            }
        }
    }

    // Verify 48 kHz waveform lock over 384 samples (8.0 ms, stride-4 = 96 taps) without sqrtf/fdiv (0.90^2 = 0.81)
    const uint32_t p2_ver = pos1_abs + static_cast<uint32_t>(best_j);
    float vdot = 0.0f;
    float ven1 = 1e-9f;
    float ven2 = 1e-9f;
    for (uint32_t k = 0u; k < 384u; k += 4u) {
        const float a1 = bass.ring[(pos1_abs + kBassBufSize - 384u + 1u + k) & kBassBufMask];
        const float a2 = bass.ring[(p2_ver + kBassBufSize - 384u + 1u + k) & kBassBufMask];
        vdot += a1 * a2;
        ven1 += a1 * a1;
        ven2 += a2 * a2;
    }
    corr_ok = (vdot > 0.0f) && ((vdot * vdot) >= (0.81f * ven1 * ven2));
    return static_cast<uint32_t>(best_j);
}

ITG_HOT_OPT void DropDsp::process_bass_wsola(const float *in, float *out, uint32_t frames)
{
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float lag_inc = 1.0f - alpha;
    const bool mix_dry = (drop_step == DROP_OD);
    const bool hold_attack = (attack_pct > 10.0f);
    const uint32_t dry_comp_delay = 597u;
    constexpr uint32_t dry_mask = kMaxDryCap - 1u;

    // Integer/fractional lag separation prevents float32 ULP quantization after >2^24 samples (~5.8 min runtime)
    auto read_cubic_lag = [&](float cur_lag) -> float {
        if (cur_lag <= 0.0f) return 0.0f;
        const uint32_t d_int = static_cast<uint32_t>(cur_lag);
        if (!bass.warm && bass.wr <= d_int + 1u) return 0.0f;
        const float d_frac = cur_lag - static_cast<float>(d_int);
        const uint32_t i1 = (bass.wr + kBassBufSize - ((d_int + 1u) & kBassBufMask)) & kBassBufMask;
        const float t = 1.0f - d_frac;
        const float y0 = bass.ring[(i1 + kBassBufSize - 1u) & kBassBufMask];
        const float y1 = bass.ring[i1];
        const float y2 = bass.ring[(i1 + 1u) & kBassBufMask];
        const float y3 = bass.ring[(i1 + 2u) & kBassBufMask];
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    };

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || absf(x) > 1e6f) x = 0.0f;

        dry_ring[dry_wr] = x;
        const float x_delayed = dry_ring[(dry_wr + kMaxDryCap - dry_comp_delay) & dry_mask];
        dry_wr = (dry_wr + 1u) & dry_mask;

        const float bp_tgt = bypassed ? 0.0f : 1.0f;
        if (bypass_fade < bp_tgt) {
            bypass_fade += bypass_fade_step;
            if (bypass_fade > bp_tgt) bypass_fade = bp_tgt;
        } else if (bypass_fade > bp_tgt) {
            bypass_fade -= bypass_fade_step;
            if (bypass_fade < bp_tgt) bypass_fade = bp_tgt;
        }

        // 15 Hz HPF preserves E1/B0 fundamentals while blocking sub-10 Hz DC/rumble
        const float x_hp = step_biquad(x, bass_hpf_15, bass.hpf_z1, bass.hpf_z2);
        bass.ring[bass.wr & kBassBufMask] = x_hp;

        // Track pick attack vs peak sustain envelope cleanly (env_slow tracks env_fast so ratio -> 1.0 in sustain)
        const float ax = absf(x_hp);
        bass.env_fast += (ax - bass.env_fast) * (ax > bass.env_fast ? 0.015f : 0.0008f);
        bass.env_slow += (bass.env_fast - bass.env_slow) * 0.0004f;
        if (bass.env_fast < 0.0003f) {
            if (bass.silent_cnt < 10000u) bass.silent_cnt++;
        } else {
            bass.silent_cnt = 0u;
        }

        // 8x decimated low-pass stream for low-CPU WSOLA correlation
        bass.lp_state += bass_lp_coeff * (x_hp - bass.lp_state);
        bass.lp_acc += bass.lp_state;
        bass.lp_cnt++;
        if (bass.lp_cnt >= kBassDecim) {
            bass.lp_ring[bass.lp_wr & kBassLpMask] = bass.lp_acc * (1.0f / static_cast<float>(kBassDecim));
            bass.lp_wr++;
            bass.lp_acc = 0.0f;
            bass.lp_cnt = 0u;
        }

        float wet = 0.0f;
        if (!bass.in_xfade) {
            wet = read_cubic_lag(bass.lag);
            // Hold lag steady at kBassIdleLag during sustained silence so phrase attacks & impulses start at ~3 ms DSP delay
            if (!(bass.silent_cnt > 2400u && bass.lag >= kBassIdleLag - 2.0f && bass.lag <= kBassIdleLag + 2.0f)) {
                bass.lag += lag_inc;
            }
            if (bass.cooldown > 0u) bass.cooldown--;

            const bool transient_rising = hold_attack && (bass.env_fast > bass.env_slow * 1.45f) && (bass.env_fast > 0.02f);
            if (bass.silent_cnt > 1440u && bass.lag > kBassIdleLag + 16.0f && (bass.warm || bass.wr > 400u)) {
                bass.lag2 = kBassIdleLag;
                bass.in_xfade = true;
                bass.xf_pos = 0u;
            } else if ((bass.warm || bass.wr > 450u) && bass.cooldown == 0u) {
                const bool force_splice = (bass.lag >= 1600.0f);
                const bool check_now = (bass.lag >= 384.0f && !transient_rising && ((bass.wr & 7u) == 0u)) || force_splice;
                if (check_now) {
                    const uint32_t d_int = static_cast<uint32_t>(bass.lag);
                    const uint32_t pos1_abs = bass.wr - d_int;
                    bool corr_ok = false;
                    const uint32_t best_j = bass_find_best_jump(pos1_abs, bass.lag, force_splice, corr_ok);
                    if (best_j > 0u && (corr_ok || force_splice)) {
                        bass.lag2 = bass.lag - static_cast<float>(best_j);
                        bass.in_xfade = true;
                        bass.xf_pos = 0u;
                    } else {
                        bass.cooldown = 96u; // Guarantee <= 1 search per 64-frame audio block
                    }
                }
            }
        } else {
            const float w = bass_fade_lut[bass.xf_pos < kBassFadeLen ? bass.xf_pos : (kBassFadeLen - 1u)];
            wet = read_cubic_lag(bass.lag) * (1.0f - w) + read_cubic_lag(bass.lag2) * w;
            bass.lag += lag_inc;
            bass.lag2 += lag_inc;
            bass.xf_pos++;
            if (bass.xf_pos >= kBassFadeLen) {
                bass.lag = bass.lag2;
                bass.in_xfade = false;
                bass.cooldown = 128u;
            }
        }
        bass.wr++;
        if (!bass.warm && bass.wr >= kBassBufSize) {
            bass.warm = true;
        }

        // Pure WSOLA output + optional CLARITY presence shelf (flat at default 65%)
        wet = step_biquad(wet, bass_pres_coeff, bass.pres_z1, bass.pres_z2);

        const float active_out = mix_dry ? (0.58f * x_delayed + 0.68f * wet) : wet;
        float y = x * (1.0f - bypass_fade) + active_out * bypass_fade;
        if (!(y == y) || absf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}

void DropDsp::process(const float *in, float *out, uint32_t frames)
{
    if (inst_mode == MODE_BASS) {
        process_bass_wsola(in, out, frames);
    } else {
        process_mode<false>(in, out, frames);
    }
}
