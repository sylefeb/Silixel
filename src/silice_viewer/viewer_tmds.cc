// @sylefeb, HDMI (TMDS) decoding for silixel_silice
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
#include <cmath>

#include "viewer_tmds.h"
#include "viewer_periph.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

// control symbols, for the control bits 00, 01, 10, 11 (blue: {vsync,hsync})
static const uint16_t c_Ctrl[4] = { 0x354, 0x0ab, 0x154, 0x2ab };

// control bits of a symbol, -1 if a data symbol
static int tmdsCtrl(uint16_t w)
{
  for (int c = 0; c < 4; ++c) {
    if (w == c_Ctrl[c]) return c;
  }
  return -1;
}

// byte of a data symbol: bit 9 inverts the low byte, bit 8 selects xor (1) or xnor
static uint8_t tmdsData(uint16_t w)
{
  uint8_t d = (uint8_t)((w & 512) ? ~w : w);
  uint8_t o = d & 1;
  for (int i = 1; i < 8; ++i) {
    int b = ((d >> i) ^ (d >> (i - 1))) & 1;
    if (!(w & 256)) b ^= 1;
    o |= (uint8_t)(b << i);
  }
  return o;
}

// symbols of the three data channels (red, green, blue), each starting at the
// rise of the clock channel shifted by offset bits
class SymbolReader
{
public:
  SymbolReader(const t_changes& c, const vector<uint64_t>& rises, double period, int offset, uint64_t t_end)
    : m_S(&c), m_Rises(rises), m_P(period), m_O(offset), m_TEnd(t_end) {}
  // reads symbol i (increasing), returns false if outside the trace
  bool read(int i, uint16_t _w[3], uint64_t& _t)
  {
    double s = (double)m_Rises[i] + m_O * m_P;
    if (s < 0) return false;
    _w[0] = _w[1] = _w[2] = 0;
    for (int k = 0; k < 10; ++k) {
      _t = (uint64_t)floor(s + (k + 0.5) * m_P);
      if (_t > m_TEnd) return false;
      uint64_t v = m_S.at(_t);
      // gpdi_dp: {clock, red, green, blue}
      _w[0] |= (uint16_t)(((v >> 2) & 1) << k);
      _w[1] |= (uint16_t)(((v >> 1) & 1) << k);
      _w[2] |= (uint16_t)(( v       & 1) << k);
    }
    return true;
  }
private:
  Sampler                 m_S;
  const vector<uint64_t>& m_Rises;
  double                  m_P;
  int                     m_O;
  uint64_t                m_TEnd;
};

// -----------------------------------------------------------------------------

bool decodeTmds(const t_trace& trace, int port, t_video& _video)
{
  t_video& V = _video;
  V = t_video();
  const t_changes& c = trace.changes[trace.vars[port].handle];
  /// symbol starts: rises of the clock channel
  vector<uint64_t> rises;
  for (size_t i = 1; i < c.times.size(); ++i) {
    if (!c.xz[i] && !c.xz[i - 1] && ((c.values[i] >> 3) & 1) && !((c.values[i - 1] >> 3) & 1)) rises.push_back(c.times[i]);
  }
  if (rises.size() < 2) { V.error = "no TMDS clock (bit 3 of the HDMI port)"; return false; }
  vector<uint64_t> d;
  for (size_t i = 1; i < rises.size(); ++i) d.push_back(rises[i] - rises[i - 1]);
  nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
  double period = (double)d[d.size() / 2] / 10.0;
  /// alignment: the offset with the most control symbols
  int n = (int)rises.size();
  int best = 0, best_cnt = -1;
  for (int o = -5; o < 5; ++o) {
    SymbolReader r(c, rises, period, o, trace.t_end);
    int cnt = 0;
    uint16_t w[3];
    uint64_t t;
    for (int i = 0; i < min(n, 20000); ++i) {
      if (!r.read(i, w, t)) continue;
      for (int k = 0; k < 3; ++k) cnt += tmdsCtrl(w[k]) >= 0;
    }
    if (cnt > best_cnt) { best = o; best_cnt = cnt; }
  }
  if (best_cnt <= 0) { V.error = "no TMDS control symbol (no blanking in the HDMI stream)"; return false; }
  /// pixels, timed at their last bit
  vector<uint8_t> hs, vs, de;
  SymbolReader    r(c, rises, period, best, trace.t_end);
  uint8_t         h = 0, v = 0;
  for (int i = 0; i < n; ++i) {
    uint16_t w[3];
    uint64_t t;
    if (!r.read(i, w, t)) continue;
    int ctrl = tmdsCtrl(w[2]);
    if (ctrl >= 0) { h = ctrl & 1; v = (ctrl >> 1) & 1; }
    V.times.push_back(t);
    V.rgb.push_back(ctrl >= 0 ? 0 : ((uint32_t)tmdsData(w[0]) << 16) | ((uint32_t)tmdsData(w[1]) << 8) | tmdsData(w[2]));
    hs.push_back(h);
    vs.push_back(v);
    de.push_back(ctrl < 0);
  }
  if (V.times.empty()) { V.error = "no TMDS symbol in the trace"; return false; }
  return analyzeVideo(V, hs, vs, de);
}

// LLM assisted <end>
