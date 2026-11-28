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
// ui.h: screen header for ITG DROP DSP standalone view.
#ifndef UI_H
#define UI_H

#include <stdint.h>
#include <resona/ui.h>
#include "params.h"

struct Screen {
    const char *title;
    float values[P_COUNT];
    int focus;
    int editing;
};

void screen_init(Screen &s, const char *title);
void screen_set(Screen &s, uint32_t index, float value);
void screen_tick(Screen &s);
void screen_draw(const Screen &s, const resona_ui *ui);
int screen_event(Screen &s, const resona_event &e);
float screen_value(const Screen &s, uint32_t index);

#endif
