// @sylefeb, video peripherals (VGA, HDMI) of silixel_silice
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
#include <functional>

#include "viewer_periph.h"
#include "viewer_video.h"
#include "viewer_tmds.h"
#include "viewer_image.h"
#include "viewer_style.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

// video screen: frames of a video output
class PeriphVideo : public Peripheral
{
public:
  typedef function<bool(t_video&)> t_decoder;
  PeriphVideo(const string& name, t_decoder decoder) : m_Name(name), m_Decoder(decoder) {}
  string name() const override { return m_Name; }
  void   decode() override     { m_Decoder(m_Video); }
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;

private:
  string    m_Name;
  t_decoder m_Decoder;
  t_video   m_Video;
  bool      m_Blanking = false; // full raster, with the blanking
  int       m_Zoom     = 1;

  int64_t beamPixel(PeriphHost& host); // last pixel at the cursor, -1 if none
};

void detectVGA(const t_trace& trace, const t_periph_options& /*opts*/, vector<unique_ptr<Peripheral> >& _found)
{
  if (!hasVideoPorts(trace)) return;
  _found.push_back(unique_ptr<Peripheral>(new PeriphVideo("VGA",
    [&trace](t_video& _v) { return decodeVideo(trace, _v); })));
}

void detectHDMI(const t_trace& trace, const t_periph_options& /*opts*/, vector<unique_ptr<Peripheral> >& _found)
{
  int port = findTopPort(trace, {"gpdi_dp", "hdmi_dp"}, 4);
  if (port < 0) return;
  _found.push_back(unique_ptr<Peripheral>(new PeriphVideo("HDMI",
    [&trace, port](t_video& _v) { return decodeTmds(trace, port, _v); })));
}

// -----------------------------------------------------------------------------

int64_t PeriphVideo::beamPixel(PeriphHost& host)
{
  const auto& t = m_Video.times;
  return (int64_t)(upper_bound(t.begin(), t.end(), host.cursor()) - t.begin()) - 1;
}

string PeriphVideo::info(PeriphHost& host)
{
  const t_video& V = m_Video;
  if (!V.error.empty()) return m_Name;
  int64_t pc = beamPixel(host);
  int64_t fc = 0;
  int     bx = 0, by = 0;
  if (pc >= 0) videoPixelPos(V, pc, fc, bx, by);
  bool vis = bx >= V.x0 && bx < V.x0 + V.w && by >= V.y0 && by < V.y0 + V.h;
  return m_Name + " " + V.mode + " (" + to_string(V.h_total) + "x" + to_string(V.v_total) + ")"
       + (pc < 0 ? "" : " │ frame " + to_string(fc) + " x=" + to_string(bx - V.x0)
                        + " y=" + to_string(by - V.y0) + (vis ? "" : " blanking"))
       + (m_Zoom > 1 ? " │ zoom ×" + to_string(m_Zoom) : "")
       + (V.no_vsync ? " │ no vsync" : "");
}

string PeriphVideo::help() const
{
  return "←→ pixel  ↑↓ line  PgUp/Dn frame  ⇧←→/h l cycle  +- zoom  0 fit  b blanking";
}

bool PeriphVideo::key(int k, PeriphHost& host)
{
  if (!m_Video.error.empty()) return false;
  const t_video& V = m_Video;
  int64_t n = (int64_t)V.times.size();
  int64_t p = beamPixel(host);
  int64_t f;
  int     x, y;
  videoPixelPos(V, max(p, (int64_t)0), f, x, y);
  // without the blanking, moves stay in the visible area
  int vx0 = V.x0, vx1 = V.x0 + V.w - 1, vy0 = V.y0, vy1 = V.y0 + V.h - 1;
  auto shown = [&](int64_t q) {
    if (m_Blanking) return true;
    int64_t qf; int qx, qy;
    videoPixelPos(V, q, qf, qx, qy);
    return qx >= vx0 && qx <= vx1 && qy >= vy0 && qy <= vy1;
  };
  // next shown pixel after q in direction d, -1 if none
  auto step = [&](int64_t q, int d) -> int64_t {
    for (q += d; q >= 0 && q < n; q += d) {
      if (shown(q)) return q;
    }
    return -1;
  };
  // line y+d, wrapping to the adjacent frame past the visible area
  auto line = [&](int d) -> int64_t {
    if (m_Blanking) return videoPixelAt(V, f, x, y + d);
    int64_t nf = f;
    int     ny = y + d;
    if      (ny < vy0) { if (d < 0) --nf; ny = d < 0 ? vy1 : vy0; }
    else if (ny > vy1) { if (d > 0) ++nf; ny = d > 0 ? vy0 : vy1; }
    return videoPixelAt(V, nf, max(vx0, min(vx1, x)), ny);
  };
  if (!m_Blanking && (k == K_PgDn || k == K_PgUp)) {
    x = max(vx0, min(vx1, x)); y = max(vy0, min(vy1, y));
  }
  int64_t to = -1;
  switch (k) {
  case K_Right: to = step(p, 1); break;
  case K_Left:  to = step(p, -1); break;
  case K_Down: case 'j': to = line(1); break;
  case K_Up:   case 'k': to = line(-1); break;
  case K_PgDn: to = videoPixelAt(V, f + 1, x, y); if (to < 0) to = step(n, -1); break;
  case K_PgUp: to = videoPixelAt(V, f - 1, x, y); if (to < 0) to = step(-1, 1); break;
  case '+': case '=': case 'z': m_Zoom = min(64, m_Zoom * 2); return true;
  case '-': case '_': case 'Z': m_Zoom = max(1, m_Zoom / 2); return true;
  case '0': m_Zoom = 1; return true;
  case 'b': m_Blanking = !m_Blanking; return true;
  default: return false;
  }
  if (to >= 0 && to < n) host.moveCursor(V.times[to]);
  return true;
}

// frame at the cursor: pixels up to the cursor, then those of the previous frame
void PeriphVideo::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  const t_video& V = m_Video;
  if (!V.error.empty()) {
    scr.put(2, y0 + 1, "no video: " + V.error, c_ErrorFg, -1);
    return;
  }
  int64_t pc = beamPixel(host);
  int64_t fc = 0;
  t_image_view view;
  if (pc >= 0) videoPixelPos(V, pc, fc, view.bx, view.by);
  view.beam = pc >= 0;
  view.zoom = m_Zoom;
  view.x0   = m_Blanking ? 0 : V.x0;  view.y0 = m_Blanking ? 0 : V.y0;
  view.w    = m_Blanking ? V.h_total : V.w; view.h = m_Blanking ? V.v_total : V.h;
  // pixel of the row, in the current frame, else in the previous one
  int64_t row = -1, cur_s = 0, cur_n = 0, prv_s = 0, prv_n = 0;
  drawImage(scr, y0, y1, view, [&](int x, int y) -> int64_t {
    if (y != row) {
      row = y;
      int64_t l = videoFrameStart(V, fc) + y;
      cur_s = videoLineStart(V, l); cur_n = videoLineStart(V, l + 1) - cur_s;
      l = videoFrameStart(V, fc - 1) + y;
      prv_s = videoLineStart(V, l); prv_n = videoLineStart(V, l + 1) - prv_s;
    }
    if (x < cur_n) {
      int64_t p = cur_s + x;
      if (p >= 0 && p <= pc) return V.rgb[p];
    }
    if (x < prv_n) {
      int64_t p = prv_s + x;
      if (p >= 0 && p <= pc) return V.rgb[p];
    }
    return -1;
  });
}

// LLM assisted <end>
