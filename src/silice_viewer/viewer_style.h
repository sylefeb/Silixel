// @sylefeb, colors of silixel_silice
/*
BSD 3-Clause License

Copyright (c) 2022, Sylvain Lefebvre (@sylefeb)
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#pragma once

#include <cstdint>

// LLM assisted <start>

// colors (256 colors palette)
const int16_t c_TitleFg   = 255;
const int16_t c_TitleBg   = 24;
const int16_t c_StatusFg  = 250;
const int16_t c_StatusBg  = 236;
const int16_t c_SelBg     = 237;
const int16_t c_CursorBg  = 239;
const int16_t c_ScopeFg   = 75;
const int16_t c_DimFg     = 244;
const int16_t c_RulerFg   = 242;
const int16_t c_CursorFg  = 214;
const int16_t c_LineBg    = 58;
const int16_t c_NoDataBg  = 235;
const int16_t c_ErrorFg   = 203;
const int16_t c_BoardBg   = 234;  // board LEDs row
const int16_t c_LedOff    = 22;
const int16_t c_LedCore   = 194;  // lit LED: core, light, glow
const int16_t c_LedLight  = 40;
const int16_t c_LedGlow   = 28;
const int16_t c_MemWriteFg    = 226; // memory views: written, read bytes
const int16_t c_MemWriteDimFg = 136; // (dim: before the access at the cursor)
const int16_t c_MemReadFg     = 46;
const int16_t c_MemReadDimFg  = 28;

// LLM assisted <end>
