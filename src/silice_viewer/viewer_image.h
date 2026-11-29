// @sylefeb, image views of silixel_silice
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

#include <functional>
#include <cstdint>
using namespace std;

#include "viewer_term.h"

// LLM assisted <start>

// window of a source image and its beam
typedef struct {
  int  x0 = 0, y0 = 0, w = 0, h = 0; // source window
  int  zoom = 1;                      // magnification of the window, centered on the beam
  int  bx = 0, by = 0;                // beam, in source pixels
  bool beam = false;                  // beam displayed
  bool   panned = false;              // centered on cx,cy instead of the beam
  double cx = 0, cy = 0;              // center, in source pixels
} t_image_view;

// source window shown, in source pixels
typedef struct {
  double x = 0, y = 0, w = 0, h = 0;
} t_image_window;

// source pixel at x,y: 0xRRGGBB, -1 if no data
typedef function<int64_t(int, int)> t_pixel_func;

// draws the window in the screen rows [y0,y1), as half block pixels,
// with ticks around the image pointing at the beam; returns the window shown
t_image_window drawImage(TermScreen& scr, int y0, int y1, const t_image_view& view, const t_pixel_func& pixel);

// LLM assisted <end>
