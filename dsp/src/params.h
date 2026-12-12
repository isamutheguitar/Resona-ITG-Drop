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
// params.h: parameters for ITG DROP DSP (org.itg.drop-dsp).
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>
#include <resona/module.h>

enum Param : uint32_t {
    P_BYPASS = 0,
    P_DROP_STEP = 1,
    P_CLARITY = 2,
    P_ATTACK = 3,
    P_MODE = 4,
    P_COUNT = 5,
};

enum InstMode : uint32_t {
    MODE_GUITAR = 0,
    MODE_BASS = 1,
    MODE_COUNT = 2,
};

enum DropStep : uint32_t {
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

static const char *const kBypassChoices[2] = {"ACTIVE", "BYPASS"};
static const char *const kDropChoices[DROP_COUNT] = {
    "-1", "-2", "-3", "-4", "-5", "-6", "-7", "OCT", "O+D"
};
static const char *const kModeChoices[MODE_COUNT] = {"SMOOTH", "TIGHT"};

// Semitone drop amount for each of the 9 steps
static constexpr int8_t kDropSemitones[DROP_COUNT] = {
    -1, -2, -3, -4, -5, -6, -7, -12, -12
};

// Precomputed exact pitch ratios alpha = 2^(semitones / 12)
static constexpr float kDropAlpha[DROP_COUNT] = {
    0.94387431f,  // -1 st
    0.89089872f,  // -2 st
    0.84089642f,  // -3 st
    0.79370053f,  // -4 st
    0.74915354f,  // -5 st
    0.70710678f,  // -6 st
    0.66741993f,  // -7 st
    0.50000000f,  // OCT (-12 st)
    0.50000000f,  // O+D (-12 st + latency-compensated dry)
};

// name (<= 12 chars), min, max, default, unit
const resona_param kParams[P_COUNT] = {
    {"BYPASS",    0.0f,   1.0f,  0.0f, ""},
    {"DROP STEP", 0.0f,   8.0f,  2.0f, ""},
    {"CLARITY",   0.0f, 100.0f, 65.0f, "%"},
    {"ATTACK",    0.0f, 100.0f, 80.0f, "%"},
    {"MODE",      0.0f,   1.0f,  1.0f, ""},
};

const resona_param_ext kParamExt[P_COUNT] = {
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, 2u, kBypassChoices},
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, DROP_COUNT, kDropChoices},
    {RESONA_PARAM_STEPPED, 5.0f, 0u, nullptr},
    {RESONA_PARAM_STEPPED, 5.0f, 0u, nullptr},
    {RESONA_PARAM_CHOICE | RESONA_PARAM_STEPPED, 1.0f, MODE_COUNT, kModeChoices},
};

#endif
