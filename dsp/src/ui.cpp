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
// ui.cpp: compact standalone module UI for ITG DROP DSP.
#include "ui.h"
#include <resona/ui.h>

namespace {

constexpr uint16_t COL_BG      = RESONA_RGB(10, 12, 16);
constexpr uint16_t COL_PANEL   = RESONA_RGB(22, 26, 34);
constexpr uint16_t COL_CRIMSON = RESONA_RGB(235, 36, 48);
constexpr uint16_t COL_ORANGE  = RESONA_RGB(255, 110, 32);
constexpr uint16_t COL_WHITE   = RESONA_RGB(242, 245, 250);
constexpr uint16_t COL_DIM     = RESONA_RGB(115, 126, 144);

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

void screen_init(Screen &s, const char *title)
{
    s.title = title;
    for (uint32_t i = 0; i < P_COUNT; ++i) s.values[i] = kParams[i].def;
    s.focus = 1;  // DROP STEP default focus
    s.editing = 0;
}

void screen_set(Screen &s, uint32_t index, float value)
{
    if (index < P_COUNT) {
        s.values[index] = clampf(value, kParams[index].min, kParams[index].max);
    }
}

void screen_tick(Screen &) {}

float screen_value(const Screen &s, uint32_t index)
{
    return index < P_COUNT ? s.values[index] : 0.0f;
}

int screen_event(Screen &s, const resona_event &e)
{
    if (e.input == RESONA_INPUT_SELECTOR) {
        if (e.kind == RESONA_EVENT_TURN) {
            s.focus = (s.focus + e.value) % static_cast<int>(P_COUNT);
            if (s.focus < 0) s.focus += static_cast<int>(P_COUNT);
        } else if (e.kind == RESONA_EVENT_CLICK) {
            s.editing = !s.editing;
        }
        return -1;
    }
    if (e.input == RESONA_INPUT_CUSTOMIZE) {
        const uint32_t idx = static_cast<uint32_t>(s.focus);
        if (e.kind == RESONA_EVENT_TURN) {
            const float step = kParamExt[idx].step > 0.0f ? kParamExt[idx].step : 1.0f;
            s.values[idx] = clampf(s.values[idx] + static_cast<float>(e.value) * step, kParams[idx].min, kParams[idx].max);
            return static_cast<int>(idx);
        } else if (e.kind == RESONA_EVENT_CLICK) {
            s.values[P_BYPASS] = (s.values[P_BYPASS] >= 0.5f) ? 0.0f : 1.0f;
            return static_cast<int>(P_BYPASS);
        } else if (e.kind == RESONA_EVENT_LONG) {
            s.values[idx] = kParams[idx].def;
            return static_cast<int>(idx);
        }
    }
    return -1;
}

void screen_draw(const Screen &s, const resona_ui *ui)
{
    if (!ui || !ui->clear) return;
    ui->clear(ui->ctx, COL_BG);

    // Header
    ui->rect(ui->ctx, 0, 0, ui->width, 24, COL_PANEL);
    ui->text(ui->ctx, 10, 6, 2u, COL_WHITE, s.title ? s.title : "ITG DROP");
    const bool bp = (s.values[P_BYPASS] >= 0.5f);
    resona_ui_ellipse_fill(ui, ui->width - 66, 12, 4, 4, bp ? COL_DIM : COL_CRIMSON);
    ui->text(ui->ctx, ui->width - 56, 8, 1u, bp ? COL_DIM : COL_WHITE, bp ? "BYPASS" : "ACTIVE");

    // 5 compact tiles matching ITG DROP DSP parameters (BYPASS, DROP, CLARITY, ATTACK, MODE)
    const int w = 56;
    for (uint32_t i = 0; i < P_COUNT; ++i) {
        const int x = 8 + static_cast<int>(i) * 62;
        const bool sel = (static_cast<int>(i) == s.focus);
        ui->rect(ui->ctx, x, 34, w, 124, COL_PANEL);
        resona_ui_frame(ui, x, 34, w, 124, 1, sel ? COL_CRIMSON : COL_DIM);

        const int title_w = (i == P_BYPASS) ? 36 : (i == P_DROP_STEP) ? 54 : (i == P_CLARITY) ? 42 : (i == P_ATTACK) ? 36 : 24;
        ui->text(ui->ctx, x + (w - title_w) / 2, 42, 1u, sel ? COL_WHITE : COL_DIM, kParams[i].name);

        const uint16_t mode_col = (s.values[P_MODE] >= 0.5f) ? COL_ORANGE : RESONA_RGB(0, 195, 235);
        const uint16_t accent = (i == P_DROP_STEP) ? COL_ORANGE
                                : (i == P_CLARITY) ? COL_CRIMSON
                                : (i == P_MODE)    ? mode_col
                                                   : COL_WHITE;
        const float norm = (s.values[i] - kParams[i].min) / (kParams[i].max - kParams[i].min);
        const uint32_t dots_show = static_cast<uint32_t>(norm * 13.0f + 0.5f);
        resona_ui_dots(ui, x + 28, 92, 18, 18, -135, 270, 14u, 14u, 2u, COL_BG);
        if (dots_show > 0u) {
            resona_ui_dots(ui, x + 28, 92, 18, 18, -135, 270, 14u, dots_show, 3u, accent);
        }

        if (i == P_BYPASS) {
            ui->text(ui->ctx, x + 10, 134, 1u, COL_WHITE, kBypassChoices[bp ? 1 : 0]);
        } else if (i == P_DROP_STEP) {
            int st = static_cast<int>(s.values[i] + 0.5f);
            if (st < 0) st = 0;
            if (st >= static_cast<int>(DROP_COUNT)) st = static_cast<int>(DROP_COUNT) - 1;
            ui->text(ui->ctx, x + 18, 134, 1u, accent, kDropChoices[st]);
        } else if (i == P_MODE) {
            const int md = (s.values[i] >= 0.5f) ? 1 : 0;
            ui->text(ui->ctx, x + (md ? 13 : 10), 134, 1u, accent, kModeChoices[md]);
        } else {
            char buf[8];
            const int iv = static_cast<int>(s.values[i] + 0.5f);
            int pos = 0;
            if (iv >= 100) { buf[pos++] = '1'; buf[pos++] = '0'; buf[pos++] = '0'; }
            else if (iv >= 10) { buf[pos++] = static_cast<char>('0' + (iv / 10)); buf[pos++] = static_cast<char>('0' + (iv % 10)); }
            else { buf[pos++] = static_cast<char>('0' + iv); }
            buf[pos++] = '%';
            buf[pos] = '\0';
            ui->text(ui->ctx, x + 18, 134, 1u, accent, buf);
        }
    }
}
