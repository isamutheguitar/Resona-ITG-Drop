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
// DropDsp.cpp: v0.7.0 C++17 Templated 48kHz Native Hybrid MR-STFT Polyphonic Drop Shifter.
#include "DropDsp.hpp"
#include <resona/math.h>

namespace {

constexpr float kTwoPi = 6.28318530717959f;
constexpr float kPi = 3.14159265358979f;
constexpr float kInvTwoPi = 1.0f / kTwoPi;
constexpr uint32_t kTwidN = DropDsp::kMaxN;                 // 4096
constexpr uint32_t kTwidMask = kTwidN - 1u;                 // 4095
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

// 32 Bark-scaled perceptual bands covering ~70 Hz (bin 3) to ~15.5 kHz (bin 660) @ N=2048
// Scaled automatically at compile time by (N / 2048) for Bass N=4096.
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

static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len, float inv_sign, bool inverse) __attribute__((always_inline));
static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len, float inv_sign, bool inverse)
{
    const uint32_t q = len >> 2u;
    const uint32_t tw_step = kTwidN / len;
    for (uint32_t i = 0u; i < len_c; i += len) {
        uint32_t idx1 = 0u;
        for (uint32_t j = 0u; j < q; ++j) {
            const uint32_t idx2 = (idx1 << 1u) & kTwidMask;
            const uint32_t idx3 = (idx1 + idx2) & kTwidMask;
            const float w1r = twid_cos[idx1], w1i = inv_sign * twid_sin_at(twid_cos, idx1);
            const float w2r = twid_cos[idx2], w2i = inv_sign * twid_sin_at(twid_cos, idx2);
            const float w3r = twid_cos[idx3], w3i = inv_sign * twid_sin_at(twid_cos, idx3);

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

static inline void radix2_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len, float inv_sign) __attribute__((always_inline));
static inline void radix2_stage_inlined(float *re, float *im, uint32_t len_c,
                                        const float *twid_cos,
                                        uint32_t len, float inv_sign)
{
    const uint32_t q = len >> 1u;
    const uint32_t tw_step = kTwidN / len;
    for (uint32_t i = 0u; i < len_c; i += len) {
        uint32_t idx = 0u;
        for (uint32_t j = 0u; j < q; ++j) {
            const float wr = twid_cos[idx];
            const float wi = inv_sign * twid_sin_at(twid_cos, idx);
            const uint32_t p0 = i + j;
            const uint32_t p1 = p0 + q;
            const float ur = re[p0], ui = im[p0];
            const float vr = re[p1] * wr - im[p1] * wi;
            const float vi = re[p1] * wi + im[p1] * wr;
            re[p0] = ur + vr; im[p0] = ui + vi;
            re[p1] = ur - vr; im[p1] = ui - vi;
            idx += tw_step;
        }
    }
}

static void radix4_4_16_fused_stage(float *re, float *im, uint32_t len_c, bool inverse) __attribute__((noinline));
static void radix4_4_16_fused_stage(float *re, float *im, uint32_t len_c, bool inverse)
{
    const float inv_sign = inverse ? 1.0f : -1.0f;
    constexpr float kC1 = 0.9238795325f;   // cos(pi/8)
    constexpr float kS1 = 0.3826834324f;   // sin(pi/8)
    constexpr float kD  = 0.7071067812f;   // cos(pi/4) = sin(pi/4)
    const float s1 = inv_sign * kS1;
    const float c1 = kC1;
    const float d  = inv_sign * kD;

    for (uint32_t i = 0u; i < len_c; i += 16u) {
        // Stage 1 (len=4) into local y[0..15]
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

        // Stage 2 (len=16, q=4): j=0..3 using exact constants
        auto bfly4 = [&](uint32_t j, float x1r, float x1i, float x2r, float x2i, float x3r, float x3i) {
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

        // j=0: W=(1,0)
        bfly4(0u, yr[4], yi[4], yr[8], yi[8], yr[12], yi[12]);

        // j=1: w1=(kC1, s1), w2=(kD, d), w3=(kS1, inv_sign*kC1)
        {
            const float c3 = kS1, s3 = inv_sign * kC1;
            bfly4(1u,
                  yr[5] * c1 - yi[5] * s1,   yr[5] * s1 + yi[5] * c1,
                  yr[9] * kD - yi[9] * d,    yr[9] * d  + yi[9] * kD,
                  yr[13] * c3 - yi[13] * s3, yr[13] * s3 + yi[13] * c3);
        }

        // j=2: w1=(kD, d), w2=(0, inv_sign), w3=(-kD, d)
        {
            const float x2r = inverse ? -yi[10] : yi[10];
            const float x2i = inverse ?  yr[10] : -yr[10];
            bfly4(2u,
                  yr[6] * kD - yi[6] * d,      yr[6] * d + yi[6] * kD,
                  x2r, x2i,
                  -yr[14] * kD - yi[14] * d,   yr[14] * d - yi[14] * kD);
        }

        // j=3: w1=(kS1, inv_sign*kC1), w2=(-kD, d), w3=(-kC1, -s1)
        {
            const float c1b = kS1, s1b = inv_sign * kC1;
            bfly4(3u,
                  yr[7] * c1b - yi[7] * s1b,    yr[7] * s1b + yi[7] * c1b,
                  -yr[11] * kD - yi[11] * d,    yr[11] * d - yi[11] * kD,
                  -yr[15] * c1 + yi[15] * s1,   -yr[15] * s1 - yi[15] * c1);
        }
    }
}

static void radix8_len128_stage(float *re, float *im, uint32_t len_c,
                                const float *twid_cos,
                                float inv_sign) __attribute__((noinline));
static void radix8_len128_stage(float *re, float *im, uint32_t len_c,
                                const float *twid_cos,
                                float inv_sign)
{
    for (uint32_t i = 0u; i < len_c; i += 128u) {
        for (uint32_t j = 0u; j < 16u; ++j) {
            const uint32_t p0 = i + j;
            const uint32_t p1 = p0 + 16u;
            const uint32_t p2 = p0 + 32u;
            const uint32_t p3 = p0 + 48u;
            const uint32_t p4 = p0 + 64u;
            const uint32_t p5 = p0 + 80u;
            const uint32_t p6 = p0 + 96u;
            const uint32_t p7 = p0 + 112u;

            float r0 = re[p0], i0 = im[p0];
            float r1 = re[p1], i1 = im[p1];
            float r2 = re[p2], i2 = im[p2];
            float r3 = re[p3], i3 = im[p3];
            float r4 = re[p4], i4 = im[p4];
            float r5 = re[p5], i5 = im[p5];
            float r6 = re[p6], i6 = im[p6];
            float r7 = re[p7], i7 = im[p7];

            // Pass A: len=32 (tw_step = 128)
            {
                const uint32_t idx32 = j << 7u;
                const float wr = twid_cos[idx32];
                const float wi = inv_sign * twid_sin_at(twid_cos, idx32);
                float vr = r1 * wr - i1 * wi, vi = r1 * wi + i1 * wr;
                r1 = r0 - vr; i1 = i0 - vi; r0 = r0 + vr; i0 = i0 + vi;
                vr = r3 * wr - i3 * wi; vi = r3 * wi + i3 * wr;
                r3 = r2 - vr; i3 = i2 - vi; r2 = r2 + vr; i2 = i2 + vi;
                vr = r5 * wr - i5 * wi; vi = r5 * wi + i5 * wr;
                r5 = r4 - vr; i5 = i4 - vi; r4 = r4 + vr; i4 = i4 + vi;
                vr = r7 * wr - i7 * wi; vi = r7 * wi + i7 * wr;
                r7 = r6 - vr; i7 = i6 - vi; r6 = r6 + vr; i6 = i6 + vi;
            }

            // Pass B: len=64 (tw_step = 64, q = 32; +16 => +pi/2 rotation)
            {
                const uint32_t idx64 = j << 6u;
                const float c64 = twid_cos[idx64];
                const float s64 = inv_sign * twid_sin_at(twid_cos, idx64);
                // w(theta + pi/2) = (-sin(theta), inv_sign * cos(theta)) = (-s64 * inv_sign, inv_sign * c64) -> wait:
                // Since s64 = inv_sign * sin(theta), (-sin(theta), inv_sign * cos(theta)) = (-inv_sign * s64, inv_sign * c64)
                const float wbr = -inv_sign * s64;
                const float wbi = inv_sign * c64;

                float vr = r2 * c64 - i2 * s64, vi = r2 * s64 + i2 * c64;
                r2 = r0 - vr; i2 = i0 - vi; r0 = r0 + vr; i0 = i0 + vi;
                vr = r3 * wbr - i3 * wbi; vi = r3 * wbi + i3 * wbr;
                r3 = r1 - vr; i3 = i1 - vi; r1 = r1 + vr; i1 = i1 + vi;
                vr = r6 * c64 - i6 * s64; vi = r6 * s64 + i6 * c64;
                r6 = r4 - vr; i6 = i4 - vi; r4 = r4 + vr; i4 = i4 + vi;
                vr = r7 * wbr - i7 * wbi; vi = r7 * wbi + i7 * wbr;
                r7 = r5 - vr; i7 = i5 - vi; r5 = r5 + vr; i5 = i5 + vi;
            }

            // Pass C: len=128 (tw_step = 32, q = 64)
            {
                const uint32_t idxA = j << 5u;
                const uint32_t idxB = idxA + 512u;
                const float cA = twid_cos[idxA], sA = inv_sign * twid_sin_at(twid_cos, idxA);
                const float cB = twid_cos[idxB], sB = inv_sign * twid_sin_at(twid_cos, idxB);
                const float cC = -inv_sign * sA, sC = inv_sign * cA;
                const float cD = -inv_sign * sB, sD = inv_sign * cB;

                float vr = r4 * cA - i4 * sA, vi = r4 * sA + i4 * cA;
                r4 = r0 - vr; i4 = i0 - vi; r0 = r0 + vr; i0 = i0 + vi;
                vr = r5 * cB - i5 * sB; vi = r5 * sB + i5 * cB;
                r5 = r1 - vr; i5 = i1 - vi; r1 = r1 + vr; i1 = i1 + vi;
                vr = r6 * cC - i6 * sC; vi = r6 * sC + i6 * cC;
                r6 = r2 - vr; i6 = i2 - vi; r2 = r2 + vr; i2 = i2 + vi;
                vr = r7 * cD - i7 * sD; vi = r7 * sD + i7 * cD;
                r7 = r3 - vr; i7 = i3 - vi; r3 = r3 + vr; i3 = i3 + vi;
            }

            re[p0] = r0; im[p0] = i0;
            re[p1] = r1; im[p1] = i1;
            re[p2] = r2; im[p2] = i2;
            re[p3] = r3; im[p3] = i3;
            re[p4] = r4; im[p4] = i4;
            re[p5] = r5; im[p5] = i5;
            re[p6] = r6; im[p6] = i6;
            re[p7] = r7; im[p7] = i7;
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

static void calc_butterworth_hpf(float fc_hz, float fs_hz,
                                 float &b0, float &b1, float &b2, float &a1, float &a2)
{
    const float w0 = kTwoPi * fc_hz / fs_hz;
    const float cs = resona_cosf(w0);
    const float sn = resona_sinf(w0);
    const float alpha_q = sn / (2.0f * 0.70710678f);
    const float a0_inv = 1.0f / (1.0f + alpha_q);
    b0 = (0.5f * (1.0f + cs)) * a0_inv;
    b1 = -(1.0f + cs) * a0_inv;
    b2 = b0;
    a1 = (-2.0f * cs) * a0_inv;
    a2 = (1.0f - alpha_q) * a0_inv;
}

template <uint32_t N, uint32_t H, uint32_t M, uint32_t RiseLen>
static void init_stft_windows(float *wa, float *ws)
{
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t nc = N - kWaTail;
    for (uint32_t n = 0u; n < N; ++n) {
        if (n < RiseLen) {
            const float u = static_cast<float>(n) / static_cast<float>(RiseLen);
            wa[n] = 0.5f * (1.0f - resona_cosf(kPi * u));
        } else if (n < nc) {
            wa[n] = 1.0f;
        } else {
            const float u = static_cast<float>(n - nc) / static_cast<float>(kWaTail);
            wa[n] = 0.5f * (1.0f + resona_cosf(kPi * u));
        }
    }

    for (uint32_t m = 0u; m < M; ++m) {
        const float u = static_cast<float>(m + 1u) / static_cast<float>(M + 1u);
        ws[m] = 0.5f * (1.0f - resona_cosf(kTwoPi * u));
    }
    float colasum[H];
    for (uint32_t r = 0u; r < H; ++r) colasum[r] = 0.0f;
    for (uint32_t m = 0u; m < M; ++m) {
        const uint32_t n_idx = (N - M) + m;
        colasum[m % H] += wa[n_idx] * ws[m];
    }
    const float inv_halfn = 1.0f / static_cast<float>(kHalfN);
    for (uint32_t m = 0u; m < M; ++m) {
        const float s = colasum[m % H];
        if (s > 1e-6f) ws[m] = (ws[m] / s) * inv_halfn;
    }
}

}  // namespace

void DropDsp::init_tables()
{
    // 1) Dual 48 kHz 2nd-order Butterworth HPF coefficients (Guitar: 45 Hz, Bass: 22 Hz for 5-str B0)
    calc_butterworth_hpf(45.0f, fs, hpf_g_b0, hpf_g_b1, hpf_g_b2, hpf_g_a1, hpf_g_a2);
    calc_butterworth_hpf(22.0f, fs, hpf_b_b0, hpf_b_b1, hpf_b_b2, hpf_b_a1, hpf_b_a2);

    // 2) Shared cosine LUT of length kMaxN = 4096 (twid_sin derived via -N/4 phase offset)
    for (uint32_t k = 0u; k < kMaxN; ++k) {
        const float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(kMaxN);
        twid_cos[k] = resona_cosf(ang);
    }

    // 3) Palindromic Radix-(4, 4, 2, 2, 2, 4, 4) permutation for kMaxHalfN = 2048 (exact involution)
    for (uint32_t i = 0u; i < kMaxHalfN; ++i) {
        uint32_t r = ((i >> 0u) & 3u) << 9u;
        r |= ((i >> 2u) & 3u) << 7u;
        r |= ((i >> 4u) & 1u) << 6u;
        r |= ((i >> 5u) & 1u) << 5u;
        r |= ((i >> 6u) & 1u) << 4u;
        r |= ((i >> 7u) & 3u) << 2u;
        r |= ((i >> 9u) & 3u);
        bitrev_4096[i] = static_cast<uint16_t>(r);
    }

    // 4) Precompute Guitar (N=4096, Tukey r=3072) and Bass (N=4096, Hann r=3840) windows
    init_stft_windows<4096u, 128u, 512u, 3072u>(wa_guitar, ws_guitar);
    init_stft_windows<4096u, 128u, 512u, 3840u>(wa_bass, ws_bass);

    // 5) 8-point Blackman-Windowed Sinc LUT (129 x 8 entries; <= -70 dB sidelobe leakage)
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

template <bool IsBass>
constexpr uint32_t mode_spec_max()
{
    if constexpr (IsBass) return 680u;       // ~7.97 kHz @ N=4096, 48 kHz
    else return 768u;                        //  9.00 kHz @ N=4096, 48 kHz
}

template <bool IsBass>
constexpr uint32_t mode_out_zero_len()
{
    if constexpr (IsBass) return 688u;
    else return 776u;
}

template <bool IsBass, uint32_t N>
void DropDsp::rebuild_step_lut_mode()
{
    constexpr uint32_t kSpecMax = mode_spec_max<IsBass>();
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

void DropDsp::rebuild_step_lut()
{
    if (inst_mode == MODE_BASS) {
        rebuild_step_lut_mode<true, 4096u>();
    } else {
        rebuild_step_lut_mode<false, 4096u>();
    }
}

void DropDsp::init(float sample_rate)
{
    fs = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    bypass_fade_step = 1.0f / (0.003f * fs);

    // Both Guitar and Bass use N=4096, H=128, M=512, and stage0@64:
    // latency = (M - 1) + 64 = 575 samples (11.98 ms @ 48 kHz).
    total_latency_48k = (kMaxM - 1u) + 64u;

    bypassed = false;
    inst_mode = MODE_GUITAR;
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
    zero_floats(dry_ring, kMaxDryCap);
    dry_wr = 0u;

    hpf_z1 = 0.0f;
    hpf_z2 = 0.0f;

    zero_floats(in_ring, kMaxN);
    in_wr = 0u;
    zero_floats(ola_ring, kMaxOlaCap);
    ola_rd = 0u;
    hop_cnt = 0u;

    zero_floats(spec_buf_re[0], kMaxOutZeroLen);
    zero_floats(spec_buf_im[0], kMaxOutZeroLen);
    zero_floats(spec_buf_re[1], kMaxOutZeroLen);
    zero_floats(spec_buf_im[1], kMaxOutZeroLen);
    zero_floats(mag_buf[0], kMaxSpecMax + 4u);
    zero_floats(mag_buf[1], kMaxSpecMax + 4u);
    zero_floats(synth_angle, kMaxSpecMax + 4u);

    for (uint32_t b = 0u; b < kFormantBands; ++b) clarity_gain_sm[b] = 1.0f;
    hist_idx = 0u;
    mode_warmup = 2u;
    prev_hf_flux = 0.0f;
    prev_total_mag = 0.0f;
    transient_hold = 0u;
    onset_cooldown = 0u;
    stage_max_mag = 0.0f;
    stage_attack = 0.0f;
    stage_in_transient = false;
    stage_klim = (inst_mode == MODE_BASS) ? mode_spec_max<true>() : mode_spec_max<false>();
    stage_n_peaks = 0u;
}

void DropDsp::reset_for_mode_switch()
{
    // Ultra-lightweight O(M) clear for real-time audio callback
    bypass_fade = 0.0f;  // 3 ms click-free fade-in
    zero_floats(ola_ring, kMaxOlaCap);
    ola_rd = 0u;
    hop_cnt = 0u;
    stage_n_peaks = 0u;
    stage_max_mag = 0.0f;
    stage_in_transient = false;
    transient_hold = 0u;
    onset_cooldown = 0u;
    prev_hf_flux = 0.0f;
    prev_total_mag = 0.0f;
    mode_warmup = 2u;
    stage_klim = (inst_mode == MODE_BASS) ? mode_spec_max<true>() : mode_spec_max<false>();
    for (uint32_t b = 0u; b < kFormantBands; ++b) clarity_gain_sm[b] = 1.0f;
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
        case P_MODE: {
            const uint32_t next_mode = (value >= 0.5f) ? MODE_BASS : MODE_GUITAR;
            if (next_mode != inst_mode) {
                inst_mode = next_mode;
                total_latency_48k = (kMaxM - 1u) + 64u;
                reset_for_mode_switch();
                rebuild_step_lut();
            }
            break;
        }
        default:
            break;
    }
}

template <uint32_t HalfN>
void DropDsp::fft_complex(float *re, float *im, bool inverse) const
{
    radix4_4_16_fused_stage(re, im, HalfN, inverse);

    const float inv_sign = inverse ? 1.0f : -1.0f;
    if constexpr (HalfN == 1024u) {
        radix4_stage_inlined(re, im, HalfN, twid_cos, 64u, inv_sign, inverse);
        radix4_stage_inlined(re, im, HalfN, twid_cos, 256u, inv_sign, inverse);
        radix4_stage_inlined(re, im, HalfN, twid_cos, 1024u, inv_sign, inverse);
    } else {
        // 2048 complex: Palindromic Radix-(4, 4, 8, 4, 4)
        radix8_len128_stage(re, im, HalfN, twid_cos, inv_sign);
        radix4_stage_inlined(re, im, HalfN, twid_cos, 512u, inv_sign, inverse);
        radix4_stage_inlined(re, im, HalfN, twid_cos, 2048u, inv_sign, inverse);
    }
}

template <bool IsBass, uint32_t N, uint32_t M>
void DropDsp::run_stage0_fft()
{
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t nc = N - kWaTail;
    constexpr uint32_t mask = N - 1u;

    const float *wa = mode_wa<IsBass>();
    const uint16_t *bitrev = bitrev_4096;

    // 1. Load 48 kHz windowed frame directly into bit-reversed out_re/im & run complex FFT
    for (uint32_t r = 0u; r < kHalfN; ++r) {
        const uint32_t br2 = 2u * static_cast<uint32_t>(bitrev[r]);
        const uint32_t n0 = (br2 + nc) & mask;
        const uint32_t n1 = (n0 + 1u) & mask;
        out_re[r] = in_ring[(in_wr + n0) & mask] * wa[n0];
        out_im[r] = in_ring[(in_wr + n1) & mask] * wa[n1];
    }

    fft_complex<kHalfN>(out_re, out_im, false);
}

template <bool IsBass, uint32_t N, uint32_t H>
void DropDsp::run_stage1_peaks()
{
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kScale = N / 2048u;
    constexpr uint32_t kSpecMax = mode_spec_max<IsBass>();
    constexpr uint32_t kOutZeroLen = mode_out_zero_len<IsBass>();
    constexpr uint32_t kTwidScale = kTwidN / N;
    constexpr uint32_t k_lim = kSpecMax;
    constexpr uint32_t kHfBinStart = 32u * kScale;          // >= 750 Hz in both modes
    constexpr uint32_t kTransientHoldHops = (H <= 128u) ? 2u : 1u;
    constexpr uint32_t kOnsetCooldownHops = (H <= 128u) ? 18u : 9u;
    constexpr float kFluxAlpha = (H <= 128u) ? 0.16f : 0.29f;
    constexpr float kTotMagAlpha = (H <= 128u) ? 0.25f : 0.44f;

    hist_idx ^= 1u;
    const uint32_t cur = hist_idx;
    const uint32_t prv = hist_idx ^ 1u;
    float *spec_re = spec_buf_re[cur];
    float *spec_im = spec_buf_im[cur];
    const float *prev_spec_re = spec_buf_re[prv];
    const float *prev_spec_im = spec_buf_im[prv];
    float *mag = mag_buf[cur];
    const float *prev_mag = mag_buf[prv];

    const bool warming_up = (mode_warmup > 0u);
    float max_mag = 0.0f;
    float hf_flux = 0.0f;
    float hf_mag_sum = 0.0f;
    float total_mag = 0.0f;
    mag[0] = 0.0f;
    mag[1] = 0.0f;

    // 1. Fused Real-FFT spectrum unpack + magnitude & HF spectral flux scan
    {
        constexpr uint32_t mid = kHalfN >> 1u;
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

        if constexpr (kOutZeroLen <= mid) {
            for (uint32_t k = 1u; k < kOutZeroLen; ++k) {
                const uint32_t nk = kHalfN - k;
                const float ar = out_re[k], ai = out_im[k];
                const float br = out_re[nk], bi = -out_im[nk];
                const float er = 0.5f * (ar + br);
                const float ei = 0.5f * (ai + bi);
                const float or_ = 0.5f * (ai - bi);
                const float oi  = 0.5f * (br - ar);

                const uint32_t tw_idx = k * kTwidScale;
                const float wc = twid_cos[tw_idx];
                const float ws_ = -twid_sin_at(twid_cos, tw_idx);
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
        } else {
            for (uint32_t k = 1u; k < mid; ++k) {
                const uint32_t nk = kHalfN - k;
                const float ar = out_re[k], ai = out_im[k];
                const float br = out_re[nk], bi = -out_im[nk];
                const float er = 0.5f * (ar + br);
                const float ei = 0.5f * (ai + bi);
                const float or_ = 0.5f * (ai - bi);
                const float oi  = 0.5f * (br - ar);

                const uint32_t tw_idx = k * kTwidScale;
                const float wc = twid_cos[tw_idx];
                const float ws_ = -twid_sin_at(twid_cos, tw_idx);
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
    }

#if !ITG_DROP_BENCH_PASSTHROUGH
    const float alpha = kDropAlpha[drop_step < DROP_COUNT ? drop_step : DROP_M3];
    const float attack = attack_pct * 0.01f;

    if constexpr (kOutZeroLen > (kHalfN >> 1u)) {
        for (uint32_t k = 2u; k <= k_lim + 2u; ++k) {
            const float m = fast_hypot_l1(spec_re[k], spec_im[k]);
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
    }

    // 2. Strict onset/transient detector
    bool onset_trig = false;
    if (onset_cooldown > 0u) --onset_cooldown;
    if (!warming_up && attack > 0.01f && onset_cooldown == 0u &&
        total_mag > prev_total_mag * 1.12f &&
        hf_flux > 2.60f * prev_hf_flux && hf_flux > 0.25f * hf_mag_sum &&
        hf_flux > (2.0f * static_cast<float>(kScale)) && max_mag > 0.35f) {
        onset_trig = true;
        transient_hold = kTransientHoldHops;
        onset_cooldown = kOnsetCooldownHops;
    }
    if (warming_up) {
        prev_hf_flux = 0.0f;
        prev_total_mag = total_mag;
    } else {
        prev_hf_flux += (hf_flux - prev_hf_flux) * kFluxAlpha;
        prev_total_mag += (total_mag - prev_total_mag) * kTotMagAlpha;
    }
    const bool in_transient = (transient_hold > 0u);
    if (transient_hold > 0u) --transient_hold;

    // 3. Peak extraction
    constexpr uint32_t kModeMaxPeaks = IsBass ? 48u : 64u;
    constexpr float kRelFloorRatio = IsBass ? 5e-3f : 3e-3f;
    constexpr uint32_t kMergeMinK = IsBass ? 30u : 52u;     // Bass >=351Hz, Guitar >=609Hz (protects chords)
    uint16_t peaks[kMaxPeaks];
    uint32_t n_peaks = 0u;
    const float rel_floor = max_mag * kRelFloorRatio;
    const float peak_floor = (rel_floor > 2e-3f) ? rel_floor : 2e-3f;
    for (uint32_t k = 2u; k < k_lim; ++k) {
        const float m = mag[k];
        if (m > peak_floor && m >= mag[k - 1u] && m >= mag[k + 1u]) {
            // Suppress shallow M-shaped chirp/vibrato split peaks while preserving low/mid chords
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
    stage_n_peaks = 0u;
    if (n_peaks > 0u && max_mag > 1e-4f) {
        constexpr float nom_scale = kTwoPi * static_cast<float>(H) / static_cast<float>(N);
        constexpr uint32_t kTightSpacing = 7u * kScale;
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

            const float ml = mag[p - 1u], mc = mag[p], mr = mag[p + 1u];
            const float denom = ml - 2.0f * mc + mr;
            const float delta_p = (absf(denom) > 1e-6f) ? clampf(0.5f * (ml - mr) / denom, -0.5f, 0.5f) : 0.0f;
            const float k_exact = static_cast<float>(p) + delta_p;

            if (pi == 0u && p > 5u && roi_s < p - 3u) {
                roi_s = p - 3u;     // Keep sub-fundamental window skirt out of lowest peak's ROI
            }
            if (pi > 0u && (p - peaks[pi - 1u]) <= kTightSpacing) {
                if (p > 1u && roi_s < p - 1u) roi_s = p - 1u;
            }
            if (pi + 1u < n_peaks && (peaks[pi + 1u] - p) <= kTightSpacing) {
                if (roi_e > p + 2u) roi_e = p + 2u;
            }
            stage_roi_s[pi] = static_cast<uint16_t>(roi_s);
            stage_roi_e[pi] = static_cast<uint16_t>(roi_e);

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

                psi = wrap_pi(synth_angle[p] + alpha * true_adv);
                if (onset_trig && p >= kHfBinStart && attack > 0.01f) {
                    psi = wrap_pi(psi + attack * wrap_pi(theta_cur - psi));
                }
            }

            const float rot_ang = wrap_pi(psi - theta_cur);
            next_psi[pi] = psi;
            next_rot_ang[pi] = rot_ang;
            lut_sincos(rot_ang, twid_cos, stage_rot_re[pi], stage_rot_im[pi]);
        }

        for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
            const uint32_t p = peaks[pi];
            const float rot_ang = next_rot_ang[pi];
            const uint32_t roi_s = stage_roi_s[pi];
            const uint32_t roi_e = stage_roi_e[pi];

            synth_angle[p] = next_psi[pi];
            if (p > 2u && p - 1u >= roi_s) {
                synth_angle[p - 1u] = wrap_pi(fast_atan2f(spec_im[p - 1u], spec_re[p - 1u]) + rot_ang);
            }
            if (p + 1u < roi_e) {
                synth_angle[p + 1u] = wrap_pi(fast_atan2f(spec_im[p + 1u], spec_re[p + 1u]) + rot_ang);
            }
        }
        stage_n_peaks = n_peaks;
    } else {
        for (uint32_t k = 0u; k <= k_lim + 2u; ++k) synth_angle[k] = 0.0f;
    }

    if (warming_up) --mode_warmup;
    stage_max_mag = max_mag;
    stage_attack = attack;
    stage_in_transient = in_transient;
    stage_klim = k_lim;
#endif
}

template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
void DropDsp::run_main_stage0()
{
    run_stage0_fft<IsBass, N, M>();
    run_stage1_peaks<IsBass, N, H>();
}

template <bool IsBass, uint32_t N, uint32_t H>
void DropDsp::run_stage2_scatter()
{
#if !ITG_DROP_BENCH_PASSTHROUGH
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kScale = N / 2048u;
    constexpr uint32_t kOutZeroLen = mode_out_zero_len<IsBass>();
    constexpr uint32_t kClarityScale = 1u;  // Covers ~35Hz-7.73kHz across 32 Bark bands @ N=4096
    constexpr float kClaritySmooth = (H <= 128u) ? 0.14f : 0.26f;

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

    // 4b. Clear active half-spectrum & scatter rotated bins via contiguous 129x8 Sinc LUT
    constexpr uint32_t kMid = kHalfN >> 1u;
    constexpr uint32_t kClearLen = (kOutZeroLen <= kMid) ? (kHalfN - kOutZeroLen + 1u) : kHalfN;
    for (uint32_t k = 0u; k < kClearLen; ++k) {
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
            const uint32_t b0 = static_cast<uint32_t>(kClarityEdges[b]) * kClarityScale;
            const uint32_t b1 = static_cast<uint32_t>(kClarityEdges[b + 1u]) * kClarityScale;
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
            clarity_gain_sm[b] += (g - clarity_gain_sm[b]) * kClaritySmooth;
        }

        constexpr uint32_t c_first = static_cast<uint32_t>(kClarityCenters[0]) * kClarityScale;
        for (uint32_t k = 2u; k < c_first; ++k) {
            out_re[k] *= clarity_gain_sm[0];
            out_im[k] *= clarity_gain_sm[0];
        }
        for (uint32_t b = 0u; b + 1u < kFormantBands; ++b) {
            const uint32_t c0 = static_cast<uint32_t>(kClarityCenters[b]) * kClarityScale;
            const uint32_t c1 = static_cast<uint32_t>(kClarityCenters[b + 1u]) * kClarityScale;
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
        constexpr uint32_t c_last = static_cast<uint32_t>(kClarityCenters[kFormantBands - 1u]) * kClarityScale;
        for (uint32_t k = c_last; k < kOutZeroLen; ++k) {
            out_re[k] *= g_hi;
            out_im[k] *= g_hi;
        }
    }

    // 6. Unpitched attack transient HF preservation (>= ~3 kHz)
    if (in_transient && attack > 0.01f) {
        const float hf_blend = attack * 0.14f;
        constexpr uint32_t kTransBinStart = 128u * kScale;
        for (uint32_t k = kTransBinStart; k < k_lim; ++k) {
            out_re[k] += spec_re[k] * hf_blend;
            out_im[k] += spec_im[k] * hf_blend;
        }
    }

    out_re[0] = 0.0f; out_im[0] = 0.0f;
    out_re[1] = 0.0f; out_im[1] = 0.0f;
#endif
}

template <bool IsBass, uint32_t N, uint32_t M>
void DropDsp::run_stage3_ifft_ola()
{
    constexpr uint32_t kHalfN = N / 2u;
    constexpr uint32_t kWaTail = M / 2u;
    constexpr uint32_t mask = N - 1u;
    constexpr uint32_t kTwidScale = kTwidN / N;
    constexpr uint32_t kOutZeroLen = mode_out_zero_len<IsBass>();
    const float *ws = mode_ws<IsBass>();
    const uint16_t *bitrev = bitrev_4096;

    // 7. Inverse Real FFT & Synchronous Short-Window OLA (M=512 @ 48 kHz)
    {
        constexpr uint32_t mid = kHalfN >> 1u;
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

                const uint32_t tw_idx = k * kTwidScale;
                const float wc = twid_cos[tw_idx];
                const float ws_ = twid_sin_at(twid_cos, tw_idx);
                const float or_ = wc * er - ws_ * ei;
                const float oi  = wc * ei + ws_ * er;

                out_re[k]  = er - oi;
                out_im[k]  = ei + or_;
                out_re[nk] = er + oi;
                out_im[nk] = -ei + or_;
            }
        } else {
            for (uint32_t k = 1u; k < mid; ++k) {
                const uint32_t nk = kHalfN - k;
                const float ykr = out_re[k],  yki = out_im[k];
                const float ynr = out_re[nk], yni = -out_im[nk];
                const float er = 0.5f * (ykr + ynr);
                const float ei = 0.5f * (yki + yni);
                const float dr = 0.5f * (ykr - ynr);
                const float di = 0.5f * (yki - yni);

                const uint32_t tw_idx = k * kTwidScale;
                const float wc = twid_cos[tw_idx];
                const float ws_ = twid_sin_at(twid_cos, tw_idx);
                const float or_ = wc * dr - ws_ * di;
                const float oi  = wc * di + ws_ * dr;

                out_re[k]  = er - oi;
                out_im[k]  = ei + or_;
                out_re[nk] = er + oi;
                out_im[nk] = -ei + or_;
            }
        }

        // Exact involution bit-reversal in place (Palindromic Radix-(4,4,2,2,2,4,4))
        for (uint32_t i = 0u; i < kHalfN; ++i) {
            const uint32_t j = static_cast<uint32_t>(bitrev[i]);
            if (i < j) {
                const float tr = out_re[i]; out_re[i] = out_re[j]; out_re[j] = tr;
                const float ti = out_im[i]; out_im[i] = out_im[j]; out_im[j] = ti;
            }
        }

        fft_complex<kHalfN>(out_re, out_im, true);
    }

    constexpr uint32_t ola_mask = kMaxOlaCap - 1u;
    for (uint32_t m = 0u; m < M; ++m) {
        const uint32_t t = (m + N + kWaTail - M) & mask;
        const float samp = (t & 1u) ? out_im[t >> 1u] : out_re[t >> 1u];
        const uint32_t dst = (ola_rd + m) & ola_mask;
        ola_ring[dst] += samp * ws[m];
    }
}

template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
void DropDsp::run_main_stage1()
{
    run_stage2_scatter<IsBass, N, H>();
    run_stage3_ifft_ola<IsBass, N, M>();
}

template <bool IsBass, uint32_t N, uint32_t H, uint32_t M>
void DropDsp::process_mode(const float *in, float *out, uint32_t frames)
{
    constexpr uint32_t in_mask = N - 1u;
    constexpr uint32_t ola_mask = kMaxOlaCap - 1u;
    constexpr uint32_t dry_mask = kMaxDryCap - 1u;

    const uint32_t dry_comp_delay = total_latency_48k;
    const bool mix_dry = (drop_step == DROP_OD);

    const float hb0 = IsBass ? hpf_b_b0 : hpf_g_b0;
    const float hb1 = IsBass ? hpf_b_b1 : hpf_g_b1;
    const float hb2 = IsBass ? hpf_b_b2 : hpf_g_b2;
    const float ha1 = IsBass ? hpf_b_a1 : hpf_g_a1;
    const float ha2 = IsBass ? hpf_b_a2 : hpf_g_a2;

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || resona_fabsf(x) > 1e6f) x = 0.0f;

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

        // 1. 48 kHz Butterworth HPF (45 Hz Guitar / 22 Hz Bass)
        const float y_hp = hb0 * x + hpf_z1;
        const float z1n = hb1 * x - ha1 * y_hp + hpf_z2;
        const float z2n = hb2 * x - ha2 * y_hp;
        hpf_z1 = (resona_fabsf(z1n) < 1e-20f) ? 0.0f : z1n;
        hpf_z2 = (resona_fabsf(z2n) < 1e-20f) ? 0.0f : z2n;

        // 2. Main 48 kHz STFT ring & pipelined execution
        in_ring[in_wr] = y_hp;
        in_wr = (in_wr + 1u) & in_mask;
        ++hop_cnt;

        if constexpr (H == 128u) {
            // 2-stage pipeline (H=128: 64, 128 -> 575 samples / 11.98ms latency)
            if (hop_cnt == 64u) {
                run_main_stage0<IsBass, N, H, M>();
            } else if (hop_cnt >= H) {
                hop_cnt = 0u;
                run_main_stage1<IsBass, N, H, M>();
            }
        } else if constexpr (H == 192u) {
            if (hop_cnt == 64u) {
                run_stage0_fft<IsBass, N, M>();
            } else if (hop_cnt == 128u) {
                run_stage1_peaks<IsBass, N, H>();
                run_stage2_scatter<IsBass, N, H>();
            } else if (hop_cnt >= H) {
                hop_cnt = 0u;
                run_stage3_ifft_ola<IsBass, N, M>();
            }
        } else {
            if (hop_cnt == 64u) {
                run_stage0_fft<IsBass, N, M>();
            } else if (hop_cnt == 128u) {
                run_stage1_peaks<IsBass, N, H>();
            } else if (hop_cnt == 192u) {
                run_stage2_scatter<IsBass, N, H>();
            } else if (hop_cnt >= H) {
                hop_cnt = 0u;
                run_stage3_ifft_ola<IsBass, N, M>();
            }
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

void DropDsp::process(const float *in, float *out, uint32_t frames)
{
    // Single block-entry dispatch: zero per-sample mode branches inside audio loop
    if (inst_mode == MODE_BASS) {
        process_mode<true, 4096u, 128u, 512u>(in, out, frames);
    } else {
        process_mode<false, 4096u, 128u, 512u>(in, out, frames);
    }
}
