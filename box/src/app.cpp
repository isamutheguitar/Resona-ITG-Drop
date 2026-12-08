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
// app.cpp: Dedicated Box App for ITG DROP (org.itg.drop-box).
//
// Controls (Spec 3.3):
//   SELECTOR turn : Switch drop step (-1 .. -7, OCT, O+D)
//   SELECTOR press: Cycle adjustment focus (CLARITY -> ATTACK -> SW MODE)
//   SELECTOR long : Toggle GUITAR / BASS mode (550 ms hold, click-safe release)
//   ENC2 turn     : Adjust focused parameter value
//   ENC2 press    : Active / Bypass per SW MODE (LATCH or MOMENT)
// MIDI (Spec 3.4):
//   CC #80 : Effect ON/OFF (>=64 ON, <=63 OFF; consecutive >=64 toggles in LATCH)
//   CC #81 : Direct Drop Step (0..127 -> 9 steps)
//   PC 0..8: Instant Drop Step recall (-1 .. O+D)
#include <resona/effects.hpp>
#include <resona/libc.h>
#include <resona/math.h>
#include <resona/platform.h>
#include <resona/rgb.h>
#include <resona/startup_helpers.h>
#include <resona/ui.h>
#include "itg_splash.h"

namespace {

static constexpr uint32_t kStoreMagic = 0x44525031u;  // 'DRP1'
static constexpr uint16_t kStoreVersion = 1u;
static constexpr const char *kPackId = "org.itg.drop-dsp";
static constexpr const char *kPackVersion = "0.8.3";
static constexpr uint32_t kTimerSelLongId = 1u;
static constexpr uint32_t kSelLongMs = 550u;

// Pre-rendered LUT dimensions for crisp flicker-free zero-trig drawing
static constexpr int32_t kArcSize = 136;    // -68 .. +67 around (84, 98)
static constexpr int32_t kArcCx = 84;
static constexpr int32_t kArcCy = 98;
static constexpr int32_t kRingSize = 60;    // -30 .. +29 around ring centers
static constexpr int32_t kClarityCx = 200;
static constexpr int32_t kAttackCx = 276;
static constexpr int32_t kRingCy = 76;

enum DspParam : uint32_t {
    P_BYPASS = 0,
    P_DROP_STEP = 1,
    P_CLARITY = 2,
    P_ATTACK = 3,
    P_MODE = 4,
};

enum InstMode : uint8_t {
    MODE_GUITAR = 0,
    MODE_BASS = 1,
};

enum DropStep : uint8_t {
    DROP_M1 = 0,
    DROP_M2 = 1,
    DROP_M3 = 2,
    DROP_M4 = 3,
    DROP_M5 = 4,
    DROP_M6 = 5,
    DROP_M7 = 6,
    DROP_OCT = 7,
    DROP_OD = 8,
    DROP_COUNT = 9,
};

enum SwMode : uint8_t {
    SW_LATCH = 0,
    SW_MOMENT = 1,
};

enum FocusItem : uint8_t {
    FOCUS_CLARITY = 0,
    FOCUS_ATTACK = 1,
    FOCUS_SWMODE = 2,
    FOCUS_COUNT = 3,
};

struct DropStore {
    uint32_t magic;
    uint16_t version;
    uint8_t drop_step;
    uint8_t clarity_pct;
    uint8_t attack_pct;
    uint8_t sw_mode;
    uint8_t bypassed;
    uint8_t inst_mode;      // 0: GUITAR, 1: BASS (persisted cleanly inside v1 layout)
    uint8_t reserved[4];
};

struct AppState {
    const resona_platform *p;
    resona::Effects fx;
    uint32_t handle;
    bool dsp_ready;
    int dsp_error;

    DropStore store;
    FocusItem focus;
    bool dirty;
    uint8_t last_cc80;

    bool led_init;
    bool led_bypass;

    // Upper-knob (SELECTOR) long-press state machine
    bool sel_pressed;
    bool sel_long_handled;
    bool sel_has_ev_key;
    bool sel_suppress_click;
    uint32_t sel_press_ms;
    uint32_t now_ms;

    // Static LUT pointers allocated from App heap once during init()
    uint8_t *arc_lut;   // kArcSize * kArcSize: 0..8 = wedge index, 255 = blank
    uint8_t *ring_lut;  // kRingSize * kRingSize: 0..100 = clockwise % along ring, 255 = blank
};

// Modern instrument dark palette (RGB565)
static constexpr uint16_t COL_BG        = RESONA_RGB(6, 7, 10);
static constexpr uint16_t COL_WHITE     = RESONA_RGB(246, 248, 252);
static constexpr uint16_t COL_SILVER    = RESONA_RGB(218, 222, 232);
static constexpr uint16_t COL_CRIMSON   = RESONA_RGB(232, 32, 48);
static constexpr uint16_t COL_ORANGE    = RESONA_RGB(255, 68, 24);
static constexpr uint16_t COL_CYAN      = RESONA_RGB(0, 195, 235);
static constexpr uint16_t COL_AMBER     = RESONA_RGB(255, 176, 20);
static constexpr uint16_t COL_DARK_RED  = RESONA_RGB(78, 18, 24);
static constexpr uint16_t COL_CHARCOAL  = RESONA_RGB(52, 56, 64);
static constexpr uint16_t COL_TRACK     = RESONA_RGB(38, 42, 50);
static constexpr uint16_t COL_DIM       = RESONA_RGB(128, 134, 146);

static const char *const kStepMain[DROP_COUNT] = {
    "-1", "-2", "-3", "-4", "-5", "-6", "-7", "OCT", "O+D"
};

inline int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// Fast 4-quadrant atan2f via Chebyshev approximation (used ONLY once in init() for LUT build!)
float fast_atan2f(float y, float x)
{
    const float ax = resona_fabsf(x);
    const float ay = resona_fabsf(y);
    if (ax < 1e-8f && ay < 1e-8f) return 0.0f;
    const float mn = ax < ay ? ax : ay;
    const float mx = ax > ay ? ax : ay;
    const float a = mn / mx;
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = 3.14159265f - r;
    if (y < 0.0f) r = -r;
    return r;
}

void build_luts(AppState &s)
{
    s.arc_lut = static_cast<uint8_t *>(s.p->alloc(static_cast<size_t>(kArcSize * kArcSize), 16u));
    s.ring_lut = static_cast<uint8_t *>(s.p->alloc(static_cast<size_t>(kRingSize * kRingSize), 16u));

    if (s.arc_lut) {
        const int32_t half = kArcSize / 2;
        // 9 radial wedges arranged clockwise from bottom-left (-148.5 deg) to bottom-right (+148.5 deg)
        // Step = 33.0 deg; wedge width = 27.0 deg; radial gap = 6.0 deg; outer R=65, inner R=43
        for (int32_t py = 0; py < kArcSize; ++py) {
            const float dy = static_cast<float>(py - half);
            for (int32_t px = 0; px < kArcSize; ++px) {
                const float dx = static_cast<float>(px - half);
                const float r2 = dx * dx + dy * dy;
                uint8_t val = 255u;
                if (r2 >= 43.0f * 43.0f && r2 <= 65.0f * 65.0f) {
                    // Angle clockwise from 12 o'clock (0 deg = top, -90 = left, +90 = right, +/-180 = bottom)
                    const float deg = fast_atan2f(dx, -dy) * (180.0f / 3.14159265f);
                    // Shifted into [0 .. 297) across the 9 blocks centered at 0
                    const float rel = deg + 148.5f;
                    if (rel >= 0.0f && rel < 297.0f) {
                        const int32_t seg = static_cast<int32_t>(rel / 33.0f);
                        const float within = rel - static_cast<float>(seg) * 33.0f;
                        if (seg >= 0 && seg < 9 && within >= 3.0f && within <= 30.0f) {
                            val = static_cast<uint8_t>(seg);
                        }
                    }
                }
                s.arc_lut[py * kArcSize + px] = val;
            }
        }
    }

    if (s.ring_lut) {
        const int32_t half = kRingSize / 2;
        for (int32_t py = 0; py < kRingSize; ++py) {
            const float dy = static_cast<float>(py - half);
            for (int32_t px = 0; px < kRingSize; ++px) {
                const float dx = static_cast<float>(px - half);
                const float r2 = dx * dx + dy * dy;
                uint8_t val = 255u;
                if (r2 >= 21.0f * 21.0f && r2 <= 28.0f * 28.0f) {
                    // Angle clockwise from 12 o'clock: 0 .. 360 deg -> 0 .. 100
                    float deg = fast_atan2f(dx, -dy) * (180.0f / 3.14159265f);
                    if (deg < 0.0f) deg += 360.0f;
                    int32_t pct = static_cast<int32_t>(deg * (100.0f / 360.0f) + 0.5f);
                    if (pct > 100) pct = 100;
                    val = static_cast<uint8_t>(pct);
                }
                s.ring_lut[py * kRingSize + px] = val;
            }
        }
    }
}

void store_defaults(DropStore &st)
{
    st.magic = kStoreMagic;
    st.version = kStoreVersion;
    st.drop_step = DROP_M3;
    st.clarity_pct = 65u;
    st.attack_pct = 80u;
    st.sw_mode = SW_LATCH;
    st.bypassed = 0u;
    st.inst_mode = MODE_GUITAR;
    for (unsigned i = 0u; i < sizeof(st.reserved); ++i) st.reserved[i] = 0u;
}

void store_load(AppState &s)
{
    DropStore loaded{};
    if (s.p->app_store_read(0u, &loaded, sizeof(loaded)) == RESONA_OK &&
        loaded.magic == kStoreMagic &&
        loaded.version == kStoreVersion) {
        loaded.drop_step = static_cast<uint8_t>(clampi(loaded.drop_step, 0, DROP_COUNT - 1));
        loaded.clarity_pct = static_cast<uint8_t>(clampi(loaded.clarity_pct, 0, 100));
        loaded.attack_pct = static_cast<uint8_t>(clampi(loaded.attack_pct, 0, 100));
        loaded.sw_mode = (loaded.sw_mode != 0u) ? SW_MOMENT : SW_LATCH;
        loaded.bypassed = loaded.bypassed ? 1u : 0u;
        loaded.inst_mode = (loaded.inst_mode != 0u) ? MODE_BASS : MODE_GUITAR;
        s.store = loaded;
        return;
    }
    store_defaults(s.store);
}

void store_save(AppState &s)
{
    s.store.magic = kStoreMagic;
    s.store.version = kStoreVersion;
    (void)s.p->app_store_write(0u, &s.store, sizeof(s.store));
}

void sync_all_dsp(AppState &s)
{
    if (!s.dsp_ready) return;
    s.fx.param(s.handle, P_BYPASS, s.store.bypassed ? 1.0f : 0.0f);
    s.fx.param(s.handle, P_DROP_STEP, static_cast<float>(s.store.drop_step));
    s.fx.param(s.handle, P_CLARITY, static_cast<float>(s.store.clarity_pct));
    s.fx.param(s.handle, P_ATTACK, static_cast<float>(s.store.attack_pct));
    s.fx.param(s.handle, P_MODE, static_cast<float>(s.store.inst_mode));
}

void sync_input_policy(AppState &s)
{
    if (!s.p->input_config) return;
    // SELECTOR uses release-based click so long-press hold (~550ms) never triggers a premature click
    (void)s.p->input_config(RESONA_INPUT_SELECTOR, 0u);
    // Instant press-on-down response in LATCH mode; release-tracking in MOMENT mode
    const uint32_t flags = (s.store.sw_mode == SW_MOMENT) ? 0u : RESONA_INPUT_PRESS_ON_DOWN;
    (void)s.p->input_config(RESONA_INPUT_CUSTOMIZE, flags);
}

void connect_dsp(AppState &s)
{
    if (s.handle) {
        s.fx.clear_routes();
        (void)s.fx.commit();
        (void)s.fx.destroy(s.handle);
        s.handle = 0u;
    } else {
        s.dsp_error = s.fx.begin(s.p);
        if (s.dsp_error != RESONA_OK) {
            s.dsp_ready = false;
            return;
        }
    }

    s.dsp_ready = false;
    s.fx.clear_error();
    s.handle = s.fx.pack(kPackId, kPackVersion);
    if (!s.handle && (s.fx.error() == RESONA_ERR_PACK_ID || s.fx.error() == RESONA_ERR_PACK_VERSION)) {
        s.fx.clear_error();
        s.handle = s.fx.pack(kPackId);
    }
    if (!s.handle) {
        s.dsp_error = s.fx.error();
        return;
    }

    s.fx.clear_routes();
    s.fx.connect(s.fx.Guitar, s.handle, 1.0f, 0u, 0u);
    s.fx.output(s.handle, 1.0f);
    s.fx.capture(s.handle, 1.0f);
    s.fx.connect(s.fx.Usb, s.fx.Output, 1.0f, 0u, 0u);
    s.fx.connect(s.fx.Usb, s.fx.Output, 1.0f, 1u, 1u);

    s.dsp_error = s.fx.commit();
    if (s.dsp_error == RESONA_OK) {
        (void)s.fx.enable(s.handle, true);
        s.dsp_ready = true;
        sync_all_dsp(s);
    }
}

void update_rgb(AppState &s, bool force)
{
    if (!s.p->rgb_set) return;
    const bool bp = (s.store.bypassed != 0u);
    if (!force && s.led_init && s.led_bypass == bp) return;
    s.led_init = true;
    s.led_bypass = bp;

    const resona_rgb_config cfg = bp
        ? resona_rgb_solid(0u, 0u, 0u, 0u)
        : resona_rgb_solid(240u, 14u, 26u, 165u);
    (void)s.p->rgb_set(&cfg);
}

void draw_filled_circle(uint16_t *px, uint32_t stride, int32_t cx, int32_t cy, int32_t r, uint16_t col)
{
    const int32_t r2 = r * r;
    for (int32_t dy = -r; dy <= r; ++dy) {
        const int32_t py = cy + dy;
        if (py < 0 || py >= 172) continue;
        for (int32_t dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                const int32_t px_x = cx + dx;
                if (px_x >= 0 && px_x < 320) px[py * stride + px_x] = col;
            }
        }
    }
}

void draw_rounded_pill(uint16_t *px, uint32_t stride, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r,
                       uint16_t fill, uint16_t border, bool draw_border)
{
    const int32_t r_in = r - 2;
    const int32_t r2 = r * r;
    const int32_t ri2 = r_in * r_in;
    for (int32_t dy = 0; dy < h; ++dy) {
        const int32_t py = y + dy;
        if (py < 0 || py >= 172) continue;
        for (int32_t dx = 0; dx < w; ++dx) {
            const int32_t px_x = x + dx;
            if (px_x < 0 || px_x >= 320) continue;

            // Corner distance calculation
            int32_t cx = dx;
            if (dx < r) cx = r;
            else if (dx >= w - r) cx = w - r - 1;
            int32_t cy = dy;
            if (dy < r) cy = r;
            else if (dy >= h - r) cy = h - r - 1;

            const int32_t ddx = dx - cx;
            const int32_t ddy = dy - cy;
            const int32_t d2 = ddx * ddx + ddy * ddy;
            if (d2 <= r2) {
                if (draw_border && d2 > ri2) {
                    px[py * stride + px_x] = border;
                } else {
                    px[py * stride + px_x] = fill;
                }
            }
        }
    }
}

void draw_down_arrow(resona_ui *ui, int32_t cx, int32_t top_y, uint16_t col)
{
    // Crisp bold vertical shaft + triangular arrowhead matching mockup
    ui->rect(ui->ctx, cx - 2, top_y, 5, 16, col);
    for (int32_t row = 0; row < 9; ++row) {
        const int32_t half_w = 8 - row;
        ui->rect(ui->ctx, cx - half_w, top_y + 13 + row, 2 * half_w + 1, 1, col);
    }
}

void draw_screen(AppState &s)
{
    uint16_t *px = nullptr;
    uint32_t stride = 0u;
    resona_ui *ui = s.p->screen_begin(&px, &stride);
    if (!ui || !px) return;

    ui->clear(ui->ctx, COL_BG);
    const bool bp = (s.store.bypassed != 0u);
    const uint8_t step = s.store.drop_step;

    // 1. Header Bar: Bold "ITG DROP" left, Mode Badge (GUITAR/BASS) center, Crimson Dot + ACTIVE/BYPASS right
    const uint16_t hdr_title_col = bp ? COL_DIM : COL_WHITE;
    ui->text(ui->ctx, 8, 6, 2u, hdr_title_col, "ITG DROP");
    ui->text(ui->ctx, 9, 6, 2u, hdr_title_col, "ITG DROP");

    // Instrument mode pill badge in empty header gap (x=114..210, y=2..24) with large 2x font
    const bool is_bass = (s.store.inst_mode == MODE_BASS);
    const uint16_t mode_accent = is_bass ? COL_AMBER : COL_CYAN;
    const uint16_t mode_fill = bp ? COL_CHARCOAL : mode_accent;
    const uint16_t mode_txt_col = bp ? COL_DIM : COL_BG;
    draw_rounded_pill(px, stride, 114, 2, 96, 22, 11, mode_fill, mode_accent, bp);
    const char *mode_txt = is_bass ? "TIGHT" : "SMOOTH";
    const int32_t mode_tw = static_cast<int32_t>(strlen(mode_txt)) * 12 - 2;
    const int32_t mode_tx = 114 + (96 - mode_tw) / 2;
    ui->text(ui->ctx, mode_tx, 6, 2u, mode_txt_col, mode_txt);

    if (bp) {
        draw_filled_circle(px, stride, 228, 13, 6, COL_CHARCOAL);
        ui->text(ui->ctx, 240, 6, 2u, COL_DIM, "BYPASS");
    } else {
        draw_filled_circle(px, stride, 228, 13, 6, COL_CRIMSON);
        ui->text(ui->ctx, 240, 6, 2u, COL_WHITE, "ACTIVE");
        ui->text(ui->ctx, 241, 6, 2u, COL_WHITE, "ACTIVE");
    }

    // 2. Left Main Area: 9-Segment Block Arc Dial (ONLY 1 active segment illuminated!)
    if (s.arc_lut) {
        const int32_t ox = kArcCx - kArcSize / 2;
        const int32_t oy = kArcCy - kArcSize / 2;
        const uint16_t active_seg_col = bp ? COL_DIM : COL_ORANGE;
        for (int32_t y = 0; y < kArcSize; ++y) {
            const int32_t py = oy + y;
            if (py < 0 || py >= 172) continue;
            for (int32_t x = 0; x < kArcSize; ++x) {
                const uint8_t seg = s.arc_lut[y * kArcSize + x];
                if (seg < DROP_COUNT) {
                    const int32_t pxx = ox + x;
                    if (pxx >= 0 && pxx < 320) {
                        px[py * stride + pxx] = (seg == step) ? active_seg_col : COL_CHARCOAL;
                    }
                }
            }
        }
    }

    // Bottom opening legends: OCT and O+D indicator inside bottom-right gap area
    ui->text(ui->ctx, 64, 146, 1u, bp ? COL_DIM : ((step == DROP_OCT) ? COL_WHITE : COL_SILVER), "OCT");
    ui->text(ui->ctx, 94, 146, 1u, bp ? COL_DIM : ((step == DROP_OD) ? COL_WHITE : COL_SILVER), "O+D");

    // Center large step readout + bold down arrow
    const uint16_t readout_col = bp ? COL_DIM : COL_WHITE;
    if (step <= DROP_M7) {
        ui->text(ui->ctx, 48, 74, 3u, readout_col, kStepMain[step]);
        ui->text(ui->ctx, 49, 74, 3u, readout_col, kStepMain[step]);
        draw_down_arrow(ui, 100, 74, readout_col);
        ui->text(ui->ctx, 62, 106, 2u, readout_col, "SEMI");
    } else if (step == DROP_OCT) {
        ui->text(ui->ctx, 48, 76, 2u, readout_col, "OCT");
        draw_down_arrow(ui, 102, 74, readout_col);
        ui->text(ui->ctx, 56, 106, 2u, readout_col, "-12ST");
    } else {
        ui->text(ui->ctx, 48, 76, 2u, readout_col, "O+D");
        draw_down_arrow(ui, 102, 74, readout_col);
        ui->text(ui->ctx, 54, 106, 2u, readout_col, "+DRY");
    }

    // 3. Right Side: Two Rotary Ring Gauges (CLARITY + ATTACK)
    // Focused gauge: Crimson red arc & dark-red track; Unfocused gauge: White arc & neutral track.
    const struct {
        int32_t cx;
        const char *label;
        uint8_t val;
        FocusItem focus_id;
    } rings[2] = {
        {kClarityCx, "CLARITY", s.store.clarity_pct, FOCUS_CLARITY},
        {kAttackCx,  "ATTACK",  s.store.attack_pct,  FOCUS_ATTACK},
    };

    for (int i = 0; i < 2; ++i) {
        const bool is_sel = (s.focus == rings[i].focus_id);
        const uint16_t active_col = bp ? COL_DIM : (is_sel ? COL_CRIMSON : COL_WHITE);
        const uint16_t track_col  = bp ? COL_TRACK : (is_sel ? COL_DARK_RED : COL_TRACK);
        const uint16_t label_col  = bp ? COL_DIM : (is_sel ? COL_CRIMSON : COL_WHITE);
        const uint16_t val_col    = bp ? COL_DIM : COL_WHITE;
        const int32_t lw = static_cast<int32_t>(strlen(rings[i].label)) * 6;
        const int32_t lx = rings[i].cx - lw / 2;
        ui->text(ui->ctx, lx, 32, 1u, label_col, rings[i].label);
        if (is_sel) {
            ui->rect(ui->ctx, lx, 42, lw, 2, bp ? COL_DIM : COL_CRIMSON);
        }

        if (s.ring_lut) {
            const int32_t ox = rings[i].cx - kRingSize / 2;
            const int32_t oy = kRingCy - kRingSize / 2;
            for (int32_t y = 0; y < kRingSize; ++y) {
                const int32_t py = oy + y;
                if (py < 0 || py >= 172) continue;
                for (int32_t x = 0; x < kRingSize; ++x) {
                    const uint8_t pct = s.ring_lut[y * kRingSize + x];
                    if (pct <= 100u) {
                        const int32_t pxx = ox + x;
                        if (pxx >= 0 && pxx < 320) {
                            px[py * stride + pxx] = (pct <= rings[i].val) ? active_col : track_col;
                        }
                    }
                }
            }
        }

        char vbuf[8];
        s.p->format(vbuf, sizeof(vbuf), "%u%%", static_cast<unsigned>(rings[i].val));
        const int32_t vw = static_cast<int32_t>(strlen(vbuf)) * 12;
        const int32_t vx = rings[i].cx - vw / 2;
        // If 100% (4 chars * 12 = 48px), use 1x font inside inner radius; otherwise bold 2x
        if (rings[i].val >= 100u) {
            const int32_t vw1 = static_cast<int32_t>(strlen(vbuf)) * 6;
            ui->text(ui->ctx, rings[i].cx - vw1 / 2, kRingCy - 4, 1u, val_col, vbuf);
        } else {
            ui->text(ui->ctx, vx, kRingCy - 7, 2u, val_col, vbuf);
        }
    }

    // 4. Bottom Right Rounded Capsule ("SW: LATCH" or "SW: MOMENT")
    // ACTIVE: Focused -> Crimson red pill with white text; Unfocused -> White pill with black text.
    // BYPASS: Entire capsule grayed out (charcoal fill, dim gray text; subtle dim border if focused).
    const bool sw_sel = (s.focus == FOCUS_SWMODE);
    const uint16_t sw_fill = bp ? COL_CHARCOAL : (sw_sel ? COL_CRIMSON : COL_WHITE);
    const uint16_t sw_text_col = bp ? COL_DIM : (sw_sel ? COL_WHITE : COL_BG);
    draw_rounded_pill(px, stride, 166, 122, 146, 38, 19,
                      sw_fill, COL_DIM, bp && sw_sel);
    const char *sw_txt = (s.store.sw_mode == SW_LATCH) ? "SW: LATCH" : "SW: MOMENT";
    const int32_t sw_w = static_cast<int32_t>(strlen(sw_txt)) * 12;
    ui->text(ui->ctx, 166 + (146 - sw_w) / 2, 134, 2u, sw_text_col, sw_txt);
    ui->text(ui->ctx, 167 + (146 - sw_w) / 2, 134, 2u, sw_text_col, sw_txt);

    // Optional warning if DSP pack is missing on real hardware
    if (s.dsp_error != RESONA_OK && s.dsp_error != RESONA_ERR_UNSUPPORTED) {
        ui->rect(ui->ctx, 8, 158, 304, 12, COL_CRIMSON);
        ui->text(ui->ctx, 14, 160, 1u, COL_WHITE, "INSTALL ITG DROP DSP (0.8.3)");
    }

    s.p->screen_present(0, 0, 320, 172);
    s.dirty = false;
}

void cycle_focus(AppState &s)
{
    s.focus = static_cast<FocusItem>((static_cast<int>(s.focus) + 1) % FOCUS_COUNT);
    s.dirty = true;
}

void toggle_inst_mode(AppState &s)
{
    s.store.inst_mode = (s.store.inst_mode == MODE_BASS) ? MODE_GUITAR : MODE_BASS;
    store_save(s);
    if (s.dsp_ready) {
        s.fx.param(s.handle, P_MODE, static_cast<float>(s.store.inst_mode));
    }
    s.dirty = true;
}

void apply_bypass(AppState &s, bool bypassed, bool persist)
{
    s.store.bypassed = bypassed ? 1u : 0u;
    if (persist) store_save(s);
    if (s.dsp_ready) {
        s.fx.param(s.handle, P_BYPASS, s.store.bypassed ? 1.0f : 0.0f);
    }
    update_rgb(s, false);
    s.dirty = true;
}

int init(void *state, const resona_platform *platform)
{
    AppState *s = static_cast<AppState *>(state);
    s->p = platform;
    s->sel_pressed = false;
    s->sel_long_handled = false;
    s->sel_has_ev_key = false;
    s->sel_suppress_click = false;
    s->sel_press_ms = 0u;
    s->now_ms = 0u;
    const int splash = resona_startup_splash_apply(platform, kItgSplash, sizeof kItgSplash);
    if (splash < 0 && splash != RESONA_ERR_UNSUPPORTED && platform && platform->log) {
        platform->log("ITG Splash: boot animation could not be saved");
    }
    store_load(*s);
    s->focus = FOCUS_CLARITY;
    s->dirty = true;
    s->last_cc80 = 0u;

    build_luts(*s);
    sync_input_policy(*s);
    connect_dsp(*s);
    update_rgb(*s, true);
    draw_screen(*s);
    return 0;
}

void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    if (!ev) return;
    s->now_ms = ev->time_ms;

    switch (ev->kind) {
        case RESONA_APP_EV_INPUT: {
            const resona_event &in = ev->u.input;
            if (in.input == RESONA_INPUT_SELECTOR) {
                if (in.kind == RESONA_EVENT_TURN) {
                    const int32_t next = clampi(static_cast<int32_t>(s->store.drop_step) + in.value,
                                                0, static_cast<int32_t>(DROP_COUNT) - 1);
                    if (next != static_cast<int32_t>(s->store.drop_step)) {
                        s->store.drop_step = static_cast<uint8_t>(next);
                        store_save(*s);
                        if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(next));
                        s->dirty = true;
                    }
                } else if (in.kind == RESONA_EVENT_LONG) {
                    // Long-press toggle (preview/fallback path if EV_KEY timer did not already fire)
                    if (!s->sel_long_handled) {
                        toggle_inst_mode(*s);
                        if (s->sel_pressed) {
                            s->sel_long_handled = true;
                        }
                        if (s->sel_has_ev_key) {
                            s->sel_suppress_click = true;
                        }
                    }
                } else if (in.kind == RESONA_EVENT_CLICK) {
                    // Suppress click that may trail a handled long press; handle short click if EV_KEY absent
                    if (s->sel_suppress_click) {
                        s->sel_suppress_click = false;
                    } else if (!s->sel_has_ev_key) {
                        cycle_focus(*s);
                    }
                }
            } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
                if (in.kind == RESONA_EVENT_TURN) {
                    switch (s->focus) {
                        case FOCUS_CLARITY: {
                            const int32_t next = clampi(static_cast<int32_t>(s->store.clarity_pct) + in.value * 5, 0, 100);
                            s->store.clarity_pct = static_cast<uint8_t>(next);
                            store_save(*s);
                            if (s->dsp_ready) s->fx.param(s->handle, P_CLARITY, static_cast<float>(next));
                            break;
                        }
                        case FOCUS_ATTACK: {
                            const int32_t next = clampi(static_cast<int32_t>(s->store.attack_pct) + in.value * 5, 0, 100);
                            s->store.attack_pct = static_cast<uint8_t>(next);
                            store_save(*s);
                            if (s->dsp_ready) s->fx.param(s->handle, P_ATTACK, static_cast<float>(next));
                            break;
                        }
                        case FOCUS_SWMODE: {
                            s->store.sw_mode = (s->store.sw_mode == SW_LATCH) ? SW_MOMENT : SW_LATCH;
                            store_save(*s);
                            sync_input_policy(*s);
                            if (s->store.sw_mode == SW_MOMENT) {
                                apply_bypass(*s, true, true);
                            }
                            break;
                        }
                        default:
                            break;
                    }
                    s->dirty = true;
                } else if (in.kind == RESONA_EVENT_CLICK) {
                    if (s->store.sw_mode == SW_LATCH) {
                        apply_bypass(*s, s->store.bypassed == 0u, true);
                    }
                }
            }
            break;
        }
        case RESONA_APP_EV_KEY: {
            if (ev->u.key.key == 0u) {
                // Upper knob (SELECTOR) raw press/release state machine: 550 ms long-press toggle
                s->sel_has_ev_key = true;
                if (ev->u.key.down != 0u) {
                    s->sel_pressed = true;
                    s->sel_long_handled = false;
                    s->sel_suppress_click = false;
                    s->sel_press_ms = ev->time_ms;
                    if (s->p->timer_start) {
                        (void)s->p->timer_start(kTimerSelLongId, kSelLongMs, 0u);
                    }
                } else {
                    if (s->p->timer_stop) {
                        s->p->timer_stop(kTimerSelLongId);
                    }
                    if (s->sel_pressed) {
                        if (s->sel_long_handled) {
                            // Released after long press already toggled mode -> suppress trailing click
                            s->sel_suppress_click = true;
                        } else {
                            // Short press released before threshold -> cycle focus cleanly
                            cycle_focus(*s);
                        }
                    }
                    s->sel_pressed = false;
                    s->sel_long_handled = false;
                }
            } else if (ev->u.key.key >= 2u) {
                if (s->store.sw_mode == SW_MOMENT) {
                    apply_bypass(*s, ev->u.key.down == 0u, false);
                } else if (ev->u.key.down) {
                    apply_bypass(*s, s->store.bypassed == 0u, true);
                }
            }
            break;
        }
        case RESONA_APP_EV_TIMER: {
            if (ev->u.timer.id == kTimerSelLongId && s->sel_pressed && !s->sel_long_handled) {
                s->sel_long_handled = true;
                s->sel_suppress_click = true;
                toggle_inst_mode(*s);
            }
            break;
        }
        case RESONA_APP_EV_MIDI: {
            if (ev->u.midi.len >= 2u && ev->u.midi.data) {
                const uint8_t status = ev->u.midi.data[0] & 0xF0u;
                if (status == 0xB0u && ev->u.midi.len >= 3u) {
                    const uint8_t cc = ev->u.midi.data[1] & 0x7Fu;
                    const uint8_t val = ev->u.midi.data[2] & 0x7Fu;
                    if (cc == 80u) {
                        if (s->store.sw_mode == SW_LATCH && val >= 64u && s->last_cc80 >= 64u) {
                            apply_bypass(*s, s->store.bypassed == 0u, true);
                        } else {
                            apply_bypass(*s, val < 64u, s->store.sw_mode == SW_LATCH);
                        }
                        s->last_cc80 = val;
                    } else if (cc == 81u) {
                        const uint8_t next = static_cast<uint8_t>(clampi((val * 9) / 128, 0, 8));
                        if (next != s->store.drop_step) {
                            s->store.drop_step = next;
                            store_save(*s);
                            if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(next));
                            s->dirty = true;
                        }
                    }
                } else if (status == 0xC0u) {
                    // Program Change PC 0..8 -> Drop step -1 .. O+D
                    const uint8_t pc = ev->u.midi.data[1] & 0x7Fu;
                    if (pc < DROP_COUNT) {
                        s->store.drop_step = pc;
                        store_save(*s);
                        if (s->dsp_ready) s->fx.param(s->handle, P_DROP_STEP, static_cast<float>(pc));
                        s->dirty = true;
                    }
                }
            }
            break;
        }
        case RESONA_APP_EV_CHANGED: {
            if (ev->u.changed.what == RESONA_CHANGED_MODELS) {
                connect_dsp(*s);
                s->dirty = true;
            }
            break;
        }
        case RESONA_APP_EV_AUDIO: {
            if (s->dsp_ready) sync_all_dsp(*s);
            break;
        }
        default:
            break;
    }
}

void frame(void *state, uint32_t ms)
{
    AppState *s = static_cast<AppState *>(state);
    s->now_ms = ms;
    if (s->sel_pressed && !s->sel_long_handled && (ms - s->sel_press_ms >= kSelLongMs)) {
        s->sel_long_handled = true;
        s->sel_suppress_click = true;
        toggle_inst_mode(*s);
    }
    if (s->dirty) {
        draw_screen(*s);
    }
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    RESONA_APP_ID, RESONA_APP_NAME, RESONA_APP_VERSION,
    sizeof(AppState), 32768u,
    init, event, frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
