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

#include <cmath>
#include <vector>
#include <algorithm>

#include "viewer_image.h"
#include "viewer_style.h"

// LLM assisted <start>

t_image_window drawImage(TermScreen& scr, int y0, int y1, const t_image_view& view, const t_pixel_func& pixel)
{
  int  W   = scr.w;
  bool web = scr.cell_w > 0 && scr.cell_h > 0;
  /// layout: beam ticks around the image; half block pixels, or device pixels (web)
  int aw = W - 2, ah = y1 - y0 - 2;
  if (aw < 2 || ah < 1) return t_image_window();
  int pw = web ? aw * scr.cell_w : aw, ph = web ? ah * scr.cell_h : 2 * ah;
  // source window, centered on the beam (or the pan center) when zoomed
  int    wx = view.x0, wy = view.y0, ww = view.w, wh = view.h;
  int    bx = view.bx, by = view.by;
  double sw = (double)ww / view.zoom, sh = (double)wh / view.zoom;
  double s  = max(sw / pw, sh / ph);  // source pixels per screen pixel
  int    mag = 1;                     // screen pixels per source pixel, when magnified
  if (s < 1.0) { mag = web ? (int)floor(1.0 / s) : (int)ceil(1.0 / s); s = 1.0 / mag; }
  int    dw = min(pw, (int)ceil(sw / s)), dh = min(ph, (int)ceil(sh / s));
  int    ox = (pw - dw) / 2, oy = ((ph - dh) / 2) & ~1;
  sw = min(sw, dw * s); sh = min(sh, dh * s);
  double pcx = view.panned ? view.cx : bx, pcy = view.panned ? view.cy : by;
  double sx = max((double)wx, min(wx + ww - sw, pcx - sw / 2));
  double sy = max((double)wy, min(wy + wh - sh, pcy - sh / 2));
  // magnified: align on source pixels
  if (mag > 1) { sx = floor(sx); sy = floor(sy); }
  t_image_window shown;
  shown.x = sx; shown.y = sy; shown.w = sw; shown.h = sh;
  // source range [a,b) under screen pixel i, from source origin o
  auto span = [&](double o, int i, int& a, int& b) {
    if (mag > 1) { a = (int)o + i / mag; b = a + 1; return; }
    a = (int)floor(o + i * s);
    b = max(a + 1, (int)ceil(o + (i + 1) * s));
  };
  int ry0 = (int)floor(sy), ry1 = min(wy + wh, (int)ceil(sy + sh));
  // screen pixel i,j, box filtered: 0xRRGGBB, -1 if no data
  auto filtered = [&](int i, int j) -> int64_t {
    int ya, yb, xa, xb;
    span(sy, j, ya, yb);
    ya = max(ya, ry0); yb = min(yb, ry1);
    span(sx, i, xa, xb);
    xb = min(xb, wx + ww);
    uint32_t r = 0, g = 0, b = 0, cnt = 0;
    for (int yy = ya; yy < yb; ++yy) {
      for (int xx = xa; xx < xb; ++xx) {
        int64_t c = pixel(xx, yy);
        if (c < 0) continue;
        r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; ++cnt;
      }
    }
    return cnt == 0 ? -1 : (int64_t)(((r / cnt) << 16) | ((g / cnt) << 8) | (b / cnt));
  };
  // beam, covering the screen pixels [bi0,bi1)x[bj0,bj1) of its source pixel
  int bi0, bj0;
  if (mag > 1) { bi0 = (bx - (int)sx) * mag; bj0 = (by - (int)sy) * mag; }
  else         { bi0 = (int)floor((bx - sx) / s); bj0 = (int)floor((by - sy) / s); }
  if (web) {
    /// image under transparent cells, one pixel per source pixel when magnified
    t_screen_image im;
    im.cx = 0; im.cy = y0; im.cw = W; im.ch = y1 - y0;
    im.ox = scr.cell_w + ox; im.oy = scr.cell_h + oy;
    im.dw = dw; im.dh = dh;
    im.scale = mag;
    im.w = (dw + mag - 1) / mag; im.h = (dh + mag - 1) / mag;
    im.rgb.resize((size_t)im.w * im.h);
    uint32_t nodata = termColorRGB(c_NoDataBg, 0);
    for (int j = 0; j < im.h; ++j) {
      for (int i = 0; i < im.w; ++i) {
        int64_t c = filtered(i * mag, j * mag);
        im.rgb[i + (size_t)j * im.w] = c < 0 ? nodata : (uint32_t)c;
      }
    }
    int ib = bi0 / mag, jb = bj0 / mag;
    if (view.beam && bi0 >= 0 && bj0 >= 0 && ib < im.w && jb < im.h) {
      im.bx = ib; im.by = jb;
      im.rgb[ib + (size_t)jb * im.w] = termColorRGB(c_CursorFg, 0);
    }
    for (int y = y0; y < y1; ++y) scr.fill(0, W, y, ' ', -1, c_Transparent);
    scr.images.push_back(move(im));
    return shown;
  }
  // screen pixels
  vector<int32_t> img(pw * ph, -1);
  for (int j = 0; j < dh; ++j) {
    for (int i = 0; i < dw; ++i) {
      int64_t c = filtered(i, j);
      img[(ox + i) + (oy + j) * pw] = c < 0 ? c_NoDataBg : termRGB((uint32_t)c);
    }
  }
  int bi1 = min(dw, bi0 + mag), bj1 = min(dh, bj0 + mag);
  bi0 = max(0, bi0); bj0 = max(0, bj0);
  if (view.beam && bi0 < bi1 && bj0 < bj1) {
    for (int j = bj0; j < bj1; ++j) {
      for (int i = bi0; i < bi1; ++i) {
        img[(ox + i) + (oy + j) * pw] = c_CursorFg;
      }
    }
    int bi = (bi0 + bi1 - 1) / 2, bj = (bj0 + bj1 - 1) / 2;
    int cy = y0 + 1 + (oy + bj) / 2;
    scr.putChar(1 + ox + bi, y0, 0x25bc /*▼*/, c_CursorFg, -1);
    scr.putChar(1 + ox + bi, y1 - 1, 0x25b2 /*▲*/, c_CursorFg, -1);
    scr.putChar(0, cy, 0x25b6 /*▶*/, c_CursorFg, -1);
    scr.putChar(W - 1, cy, 0x25c0 /*◀*/, c_CursorFg, -1);
  }
  // cells: upper half block, top pixel as foreground, bottom pixel as background
  for (int cy = 0; cy < ah; ++cy) {
    for (int cx = 0; cx < aw; ++cx) {
      int32_t top = img[cx + 2 * cy * pw], bot = img[cx + (2 * cy + 1) * pw];
      if (top < 0 && bot < 0) continue;
      if (top < 0) scr.putChar(1 + cx, y0 + 1 + cy, 0x2584 /*▄*/, bot, -1);
      else         scr.putChar(1 + cx, y0 + 1 + cy, 0x2580 /*▀*/, top, bot);
    }
  }
  return shown;
}

// LLM assisted <end>
