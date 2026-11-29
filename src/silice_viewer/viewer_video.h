// @sylefeb, video frames for silixel_silice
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

#include <vector>
#include <string>
#include <cstdint>
using namespace std;

#include "viewer_trace.h"

// LLM assisted <start>

// video output of a trace (VGA like: sync pulses and r,g,b sampled on a pixel clock,
// or HDMI: decoded TMDS symbols)
typedef struct {
  string           error;     // empty if decoded
  int              clock = -1, hs = -1, vs = -1, r = -1, g = -1, b = -1; // var indices
  vector<uint64_t> times;     // posedges of the pixel clock, one pixel each
  vector<uint32_t> rgb;       // per pixel, 0xRRGGBB, sampled before the posedge
  vector<int>      lines;     // line starts (pixel index of the hsync pulses)
  vector<int>      frames;    // frame starts (line index of the vsync pulses)
  bool             no_vsync = false;
  int              h_total = 0, v_total = 0;
  int              x0 = 0, y0 = 0, w = 0, h = 0; // visible area, from the sync pulses
  string           mode;      // e.g. 640x480
} t_video;

// true if the top module has video ports (horizontal sync and a color)
bool    hasVideoPorts(const t_trace& trace);
// finds the video signals and decodes the pixels, returns false and sets _video.error on failure
bool    decodeVideo(const t_trace& trace, t_video& _video);
// lines, frames, raster size and visible area of the pixels in _video (times, rgb), from
// the sync levels per pixel (vs may be empty) and the data enable (may be empty, the
// visible area is then the standard mode, or the extent of the non black pixels)
bool    analyzeVideo(t_video& _video, const vector<uint8_t>& hs, const vector<uint8_t>& vs, const vector<uint8_t>& de);
// pixel index of the start of line l, extrapolated before and after the trace
int64_t videoLineStart(const t_video& v, int64_t l);
// line index of the start of frame f, extrapolated before and after the trace
int64_t videoFrameStart(const t_video& v, int64_t f);
// frame, x and y of pixel p
void    videoPixelPos(const t_video& v, int64_t p, int64_t& _f, int& _x, int& _y);
// pixel index at x,y of frame f, -1 if not in the trace
int64_t videoPixelAt(const t_video& v, int64_t f, int x, int y);

// LLM assisted <end>
