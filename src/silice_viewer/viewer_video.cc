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

#include <algorithm>
#include <climits>
#include <set>

#include "viewer_video.h"
#include "viewer_periph.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

// standard modes, origin of the visible area from the start of the sync pulses
typedef struct { int h_total, v_total, w, h, x0, y0; } t_mode;
static const t_mode c_Modes[] = {
  {  800,  525,  640,  480, 144, 35 },
  { 1056,  628,  800,  600, 216, 27 },
  { 1344,  806, 1024,  768, 296, 35 },
  { 1650,  750, 1280,  720, 260, 25 },
  { 2200, 1125, 1920, 1080, 192, 41 },
};

// signal names, in order of preference
static const vector<string> c_ClockNames = {"video_clock", "vga_clock", "pixel_clock", "pix_clock", "video_clk", "vga_clk", "pix_clk"};
static const vector<string> c_HsNames    = {"video_hs", "vga_hs", "hsync", "video_hsync", "vga_hsync", "hs"};
static const vector<string> c_VsNames    = {"video_vs", "vga_vs", "vsync", "video_vsync", "vga_vsync", "vs"};
static const vector<string> c_RNames     = {"video_r", "vga_r", "video_red", "vga_red", "red"};
static const vector<string> c_GNames     = {"video_g", "vga_g", "video_green", "vga_green", "green"};
static const vector<string> c_BNames     = {"video_b", "vga_b", "video_blue", "vga_blue", "blue"};

static int64_t floorDiv(int64_t a, int64_t b)
{
  return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static int median(vector<int> v)
{
  if (v.empty()) return 0;
  nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

// posedges of a clock signal
static vector<uint64_t> posedgesOf(const t_changes& c)
{
  vector<uint64_t> p;
  for (size_t i = 1; i < c.times.size(); ++i) {
    if ((c.values[i] & 1) && !c.xz[i] && !(c.values[i - 1] & 1)) p.push_back(c.times[i]);
  }
  return p;
}

// pixel clock of a trace without a named one: the slowest clock such that the sync
// signals change right after its posedges (they are registered in its domain, e.g. a
// PLL output) and the colors rarely change twice in a period (they may be registered
// in a faster domain and glitch, e.g. when blanked from the sync domain), -1 if none
// (the design clock is then used)
static int findPixelClock(const t_trace& trace, const vector<int>& syncs, const vector<int>& colors)
{
  if (trace.posedges.size() < 2) return -1;
  // registers of a derived clock domain change up to a design clock period after its posedge
  const uint64_t tol = trace.posedges[1] - trace.posedges[0];
  // (bounded work on long traces)
  const size_t   max_changes = 100000;
  int    best   = -1;
  size_t best_n = 0;
  set<int> handles;
  for (int i = 0; i < (int)trace.vars.size(); ++i) {
    const t_var& v = trace.vars[i];
    if (v.role != e_Clock || v.width != 1 || !trace.changes[v.handle].narrow) continue;
    if (!handles.insert(v.handle).second) continue;
    vector<uint64_t> p = posedgesOf(trace.changes[v.handle]);
    if (p.size() < 2 || (best >= 0 && p.size() >= best_n)) continue;
    bool   valid   = true;
    size_t changes = 0, doubles = 0; // color changes, and those in the period of the previous one
    for (int is_color = 0; is_color < 2 && valid; ++is_color) {
      for (int s : is_color ? colors : syncs) {
        if (s < 0) continue;
        const t_changes& c = trace.changes[trace.vars[s].handle];
        size_t  n    = min(c.times.size(), max_changes);
        int64_t last = -1;
        for (size_t k = 1; k < n && valid; ++k) {
          uint64_t t = c.times[k];
          if (t < p.front()) continue; // (before the clock starts)
          auto    P   = upper_bound(p.begin(), p.end(), t) - 1;
          int64_t per = P - p.begin();
          if (is_color) {
            ++changes;
            doubles += per == last;
          } else {
            valid = t - *P <= tol;
          }
          last = per;
        }
      }
    }
    valid = valid && doubles * 16 <= changes;
    if (valid) { best = i; best_n = p.size(); }
  }
  return best;
}

// -----------------------------------------------------------------------------

bool hasVideoPorts(const t_trace& trace)
{
  return findTopPort(trace, c_HsNames, 1) >= 0
      && (findTopPort(trace, c_RNames) >= 0 || findTopPort(trace, c_GNames) >= 0 || findTopPort(trace, c_BNames) >= 0);
}

bool decodeVideo(const t_trace& trace, t_video& _video)
{
  t_video& V = _video;
  V = t_video();
  /// signals
  V.clock = findSignal(trace, c_ClockNames, 1);
  V.hs    = findSignal(trace, c_HsNames, 1);
  V.vs    = findSignal(trace, c_VsNames, 1);
  V.r     = findSignal(trace, c_RNames);
  V.g     = findSignal(trace, c_GNames);
  V.b     = findSignal(trace, c_BNames);
  if (V.hs < 0) { V.error = "no horizontal sync signal (video_hs, vga_hs, hsync)"; return false; }
  if (V.r < 0 && V.g < 0 && V.b < 0) { V.error = "no color signal (video_r/g/b, vga_r/g/b)"; return false; }
  /// pixel clock posedges: the named pixel clock, the clock domain of the video
  /// signals, or the design clock
  if (V.clock < 0) V.clock = findPixelClock(trace, {V.hs, V.vs}, {V.r, V.g, V.b});
  if (V.clock >= 0) {
    V.times = posedgesOf(trace.changes[trace.vars[V.clock].handle]);
  } else {
    V.times = trace.posedges;
  }
  if (V.times.empty()) { V.error = "no pixel clock (video_clock, or the design clock)"; return false; }
  /// samples, before each posedge
  const int  n = (int)V.times.size();
  const int *rgb_vars[3] = {&V.r, &V.g, &V.b};
  Sampler    s_hs(&trace.changes[trace.vars[V.hs].handle]);
  Sampler    s_vs(V.vs >= 0 ? &trace.changes[trace.vars[V.vs].handle] : NULL);
  Sampler    s_c[3] = {Sampler(NULL), Sampler(NULL), Sampler(NULL)};
  int        bits[3] = {0, 0, 0};
  for (int k = 0; k < 3; ++k) {
    if (*rgb_vars[k] < 0) continue;
    const t_var& v = trace.vars[*rgb_vars[k]];
    s_c[k] = Sampler(&trace.changes[v.handle]);
    bits[k] = min(v.width, 32);
  }
  vector<uint8_t> hs(n), vs(V.vs >= 0 ? n : 0);
  V.rgb.resize(n);
  for (int i = 0; i < n; ++i) {
    uint64_t t = V.times[i] > 0 ? V.times[i] - 1 : 0;
    hs[i] = (uint8_t)(s_hs.at(t) & 1);
    if (V.vs >= 0) vs[i] = (uint8_t)(s_vs.at(t) & 1);
    uint32_t px = 0;
    for (int k = 0; k < 3; ++k) {
      uint64_t c = bits[k] > 0 ? s_c[k].at(t) : 0;
      uint64_t m = bits[k] > 0 ? ((1ull << bits[k]) - 1) : 1;
      px = (px << 8) | (uint32_t)(bits[k] > 0 ? (c & m) * 255 / m : 0);
    }
    V.rgb[i] = px;
  }
  return analyzeVideo(V, hs, vs, vector<uint8_t>());
}

bool analyzeVideo(t_video& _video, const vector<uint8_t>& hs, const vector<uint8_t>& vs, const vector<uint8_t>& de)
{
  t_video& V = _video;
  const int n = (int)V.times.size();
  /// sync pulses: the less frequent level
  int hs_ones = 0, vs_ones = 0;
  for (uint8_t h : hs) hs_ones += h;
  for (uint8_t v : vs) vs_ones += v;
  uint8_t hs_on = hs_ones * 2 < n ? 1 : 0;
  uint8_t vs_on = vs_ones * 2 < n ? 1 : 0;
  vector<int> vs_starts;
  for (int i = 1; i < n; ++i) {
    if (hs[i] == hs_on && hs[i - 1] != hs_on) V.lines.push_back(i);
    if (!vs.empty() && vs[i] == vs_on && vs[i - 1] != vs_on) vs_starts.push_back(i);
  }
  if (V.lines.size() < 2) { V.error = "less than two horizontal sync pulses"; return false; }
  // a frame starts on the first line starting with or after the vsync pulse
  for (int p : vs_starts) {
    int l = (int)(lower_bound(V.lines.begin(), V.lines.end(), p) - V.lines.begin());
    if (l < (int)V.lines.size() && (V.frames.empty() || V.frames.back() != l)) V.frames.push_back(l);
  }
  /// raster size
  vector<int> d;
  for (size_t i = 1; i < V.lines.size(); ++i) d.push_back(V.lines[i] - V.lines[i - 1]);
  V.h_total = max(1, median(d));
  d.clear();
  for (size_t i = 1; i < V.frames.size(); ++i) d.push_back(V.frames[i] - V.frames[i - 1]);
  V.v_total = median(d);
  /// visible area: standard mode, or the extent of the non black pixels
  for (const t_mode& m : c_Modes) {
    if (m.h_total == V.h_total && (V.v_total == 0 || m.v_total == V.v_total)) {
      V.v_total = m.v_total;
      V.x0 = m.x0; V.y0 = m.y0; V.w = m.w; V.h = m.h;
      V.mode = to_string(m.w) + "x" + to_string(m.h);
      break;
    }
  }
  if (V.v_total == 0) V.v_total = (int)V.lines.size();
  if (V.frames.empty()) { V.frames.push_back(0); V.no_vsync = true; }
  // with a data enable: its extent (at the start and end of its runs), from the
  // first hsync pulse (before, positions are extrapolated and the stream may
  // start with the symbols output during the reset)
  if (!de.empty()) {
    int xmin = INT_MAX, ymin = INT_MAX, xmax = -1, ymax = -1;
    for (int i = V.lines.front(); i < n; ++i) {
      if (!de[i] || (i > 0 && de[i - 1] && i + 1 < n && de[i + 1])) continue;
      int64_t f; int x, y;
      videoPixelPos(V, i, f, x, y);
      xmin = min(xmin, x); xmax = max(xmax, x);
      ymin = min(ymin, y); ymax = max(ymax, y);
    }
    if (xmax >= 0) {
      V.x0 = xmin; V.y0 = ymin; V.w = xmax - xmin + 1; V.h = ymax - ymin + 1;
      V.mode = to_string(V.w) + "x" + to_string(V.h);
    }
  }
  if (V.mode.empty()) {
    int xmin = INT_MAX, ymin = INT_MAX, xmax = -1, ymax = -1;
    for (int i = 0; i < n; ++i) {
      if (V.rgb[i] == 0) continue;
      int64_t f; int x, y;
      videoPixelPos(V, i, f, x, y);
      xmin = min(xmin, x); xmax = max(xmax, x);
      ymin = min(ymin, y); ymax = max(ymax, y);
    }
    if (xmax < 0) { xmin = 0; ymin = 0; xmax = V.h_total - 1; ymax = V.v_total - 1; }
    V.x0 = xmin; V.y0 = ymin; V.w = xmax - xmin + 1; V.h = ymax - ymin + 1;
    V.mode = to_string(V.w) + "x" + to_string(V.h) + "?";
  }
  return true;
}

// -----------------------------------------------------------------------------

int64_t videoLineStart(const t_video& v, int64_t l)
{
  int64_t last = (int64_t)v.lines.size() - 1;
  if (l < 0)    return v.lines.front() + l * v.h_total;
  if (l > last) return v.lines.back() + (l - last) * v.h_total;
  return v.lines[l];
}

int64_t videoFrameStart(const t_video& v, int64_t f)
{
  int64_t last = (int64_t)v.frames.size() - 1;
  if (f < 0)    return v.frames.front() + f * v.v_total;
  if (f > last) return v.frames.back() + (f - last) * v.v_total;
  return v.frames[f];
}

// index of the last start at or before i, extrapolated with the period
static int64_t lastStart(const vector<int>& starts, int64_t period, int64_t i)
{
  auto I = upper_bound(starts.begin(), starts.end(), i);
  if (I == starts.begin()) return floorDiv(i - starts.front(), period);
  int64_t k    = (int64_t)(I - starts.begin()) - 1;
  int64_t past = i - starts[k];
  if (k == (int64_t)starts.size() - 1 && past >= period) k += past / period;
  return k;
}

void videoPixelPos(const t_video& v, int64_t p, int64_t& _f, int& _x, int& _y)
{
  int64_t l = lastStart(v.lines, v.h_total, p);
  _f = lastStart(v.frames, v.v_total, l);
  _x = (int)(p - videoLineStart(v, l));
  _y = (int)(l - videoFrameStart(v, _f));
}

int64_t videoPixelAt(const t_video& v, int64_t f, int x, int y)
{
  int64_t l = videoFrameStart(v, f) + y;
  int64_t s = videoLineStart(v, l);
  if (x < 0 || x >= videoLineStart(v, l + 1) - s) return -1;
  int64_t p = s + x;
  return (p >= 0 && p < (int64_t)v.times.size()) ? p : -1;
}

// LLM assisted <end>
