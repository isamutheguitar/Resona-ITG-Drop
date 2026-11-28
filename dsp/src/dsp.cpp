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
// dsp.cpp: bridge between Resona DSP callbacks and DropDsp.
#include "dsp.h"

void dsp_init(Dsp &d, float sample_rate)
{
    d.core.init(sample_rate);
}

void dsp_reset(Dsp &d)
{
    d.core.reset();
}

void dsp_param(Dsp &d, uint32_t index, float value)
{
    d.core.set_param(index, value);
}

void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames)
{
    d.core.process(in, out, frames);
}
