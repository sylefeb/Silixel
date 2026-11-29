// @sylefeb, OLED screen controllers for silixel_silice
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
#include <cctype>
#include <cstdio>

#include "viewer_oled.h"
#include "viewer_trace.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

static const vector<t_oled_variant> c_Variants = {
  { e_SSD1351, 128, 128 },
  { e_SSD1351, 128,  96 },
  { e_SSD1331,  96,  64 },
  { e_ST7789,  240, 320 },
  { e_ST7789,  320, 240 },
  { e_ST7789,  240, 240 },
  { e_ILI9341, 240, 320 },
  { e_ILI9341, 320, 240 },
};

static const char *c_ChipNames[] = { "SSD1351", "SSD1331", "ST7789", "ILI9341" };

static bool ssdFamily(e_oled_chip chip)
{
  return chip == e_SSD1351 || chip == e_SSD1331;
}

const vector<t_oled_variant>& oledVariants()
{
  return c_Variants;
}

string oledVariantName(const t_oled_variant& v)
{
  return string(c_ChipNames[v.chip]) + " " + to_string(v.w) + "x" + to_string(v.h);
}

bool sameVariant(const t_oled_variant& a, const t_oled_variant& b)
{
  return a.chip == b.chip && a.w == b.w && a.h == b.h;
}

bool sameCommandSet(e_oled_chip a, e_oled_chip b)
{
  return ssdFamily(a) == ssdFamily(b);
}

bool parseOledVariant(const string& str, t_oled_variant& _v, string& _err)
{
  string chip = str, size;
  size_t colon = str.find(':');
  if (colon != string::npos) { chip = str.substr(0, colon); size = str.substr(colon + 1); }
  for (auto& c : chip) c = (char)toupper(c);
  if (chip == "ILI9351") chip = "ILI9341"; // name in the Silice verilator framework
  int id = -1;
  for (int i = 0; i < (int)(sizeof(c_ChipNames) / sizeof(c_ChipNames[0])); ++i) {
    if (chip == c_ChipNames[i]) id = i;
  }
  if (id < 0) {
    _err = "unknown OLED chip '" + str.substr(0, colon) + "' (ssd1351, ssd1331, st7789, ili9341)";
    return false;
  }
  _v.chip = (e_oled_chip)id;
  if (size.empty()) {
    for (const auto& v : c_Variants) {
      if (v.chip == _v.chip) { _v = v; break; }
    }
    return true;
  }
  if (sscanf(size.c_str(), "%dx%d", &_v.w, &_v.h) != 2 || _v.w <= 0 || _v.h <= 0 || _v.w > 1024 || _v.h > 1024) {
    _err = "malformed OLED resolution '" + size + "' (expects <width>x<height>, e.g. 128x128)";
    return false;
  }
  return true;
}

string oledCommandName(e_oled_chip chip, uint8_t cmd)
{
  if (ssdFamily(chip)) {
    switch (cmd) {
    case 0x15: return "column";
    case 0x75: return "row";
    case 0x5C: return "write RAM";
    case 0xA0: return "remap";
    case 0xA1: return "start line";
    case 0xA2: return "offset";
    case 0xA4: return "normal";
    case 0xAE: return "display off";
    case 0xAF: return "display on";
    case 0xFD: return "lock";
    default:   return "";
    }
  }
  switch (cmd) {
  case 0x01: return "SWRESET";
  case 0x11: return "SLPOUT";
  case 0x13: return "NORON";
  case 0x21: return "INVON";
  case 0x28: return "DISPOFF";
  case 0x29: return "DISPON";
  case 0x2A: return "CASET";
  case 0x2B: return "RASET";
  case 0x2C: return "RAMWR";
  case 0x36: return "MADCTL";
  case 0x3A: return "COLMOD";
  case 0x51: return "brightness";
  default:   return "";
  }
}

// -----------------------------------------------------------------------------

OledController::OledController(const t_oled_variant& v) : m_V(v), m_SSD(ssdFamily(v.chip))
{
  reset();
}

void OledController::reset()
{
  m_State   = e_Idle;
  m_666     = false;
  m_MY      = m_MX = m_MV = false;
  m_XStart  = 0; m_XEnd = m_V.w - 1;
  m_YStart  = 0; m_YEnd = m_V.h - 1;
  m_X       = 0; m_Y    = 0;
}

void OledController::setVariant(const t_oled_variant& v)
{
  bool same = sameCommandSet(v.chip, m_V.chip);
  m_V   = v;
  m_SSD = ssdFamily(v.chip);
  if (!same) {
    reset();
    m_UsedW = m_UsedH = 0;
  }
}

bool OledController::byte(uint8_t b, bool dc, bool& _ram_write, t_oled_write& _w)
{
  _ram_write = false;
  // a command ends the RAM write
  if (m_State == e_Write && !dc) m_State = e_Idle;
  switch (m_State) {
  case e_Idle:
    m_Step = 0;
    if (dc) break;
    if (b == (m_SSD ? 0x15 : 0x2A))      { m_State = e_Bounds; m_X0 = true; }
    else if (b == (m_SSD ? 0x75 : 0x2B)) { m_State = e_Bounds; m_X0 = false; }
    else if (b == (m_SSD ? 0xA0 : 0x3A)) { m_State = e_Mode; }
    else if (!m_SSD && b == 0x36)        { m_State = e_Madctl; }
    else if (b == (m_SSD ? 0x5C : 0x2C)) {
      m_State = e_Write; _ram_write = true;
      m_X = m_XStart; m_Y = m_YStart; m_Step = 0;
    }
    break;
  case e_Bounds: {
    // SSD13xx: start, end; ST77xx: start, end, 16 bits each
    int& start = m_X0 ? m_XStart : m_YStart;
    int& end   = m_X0 ? m_XEnd   : m_YEnd;
    if (m_SSD) {
      if (m_Step == 0) start = b;
      else           { end = b; m_State = e_Idle; }
    } else {
      if      (m_Step == 0) start = b << 8;
      else if (m_Step == 1) start |= b;
      else if (m_Step == 2) end = b << 8;
      else                { end |= b; m_State = e_Idle; }
    }
    ++m_Step;
    break; }
  case e_Mode:
    m_666   = m_SSD ? (b & 128) != 0 : ((b >> 4) & 7) == 6;
    m_State = e_Idle;
    break;
  case e_Madctl:
    // MY MX MV ML RGB MH - -
    m_MY    = (b & 128) != 0;
    m_MX    = (b &  64) != 0;
    m_MV    = (b &  32) != 0;
    m_State = e_Idle;
    break;
  case e_Write:
    m_C[m_Step++] = b;
    if (m_Step == (m_666 ? 3 : 2)) {
      m_Step = 0;
      uint32_t r, g, bl;
      if (m_666) {
        // SSD13xx: 6 bits in the low bits; ST77xx: 6 bits in the high bits
        auto c = [&](uint8_t v) -> uint32_t { return m_SSD ? (v & 63) * 255 / 63 : v & 0xfc; };
        r = c(m_C[0]); g = c(m_C[1]); bl = c(m_C[2]);
      } else {
        r  = (m_C[0] >> 3) * 255 / 31;
        g  = (((m_C[0] & 7) << 3) | (m_C[1] >> 5)) * 255 / 63;
        bl = (m_C[1] & 31) * 255 / 31;
      }
      _w.rgb = (r << 16) | (g << 8) | bl;
      // frame memory column and row: MV exchanges, then MX and MY mirror
      int col = m_MV ? m_Y : m_X;
      int row = m_MV ? m_X : m_Y;
      m_UsedW = max(m_UsedW, col + 1);
      m_UsedH = max(m_UsedH, row + 1);
      if (m_MX) col = m_V.w - 1 - col;
      if (m_MY) row = m_V.h - 1 - row;
      _w.x   = (uint16_t)(((col % m_V.w) + m_V.w) % m_V.w);
      _w.y   = (uint16_t)(((row % m_V.h) + m_V.h) % m_V.h);
      if (++m_X > m_XEnd) {
        m_X = m_XStart;
        if (++m_Y > m_YEnd) m_Y = m_YStart;
      }
      return true;
    }
    break;
  }
  return false;
}

// -----------------------------------------------------------------------------

bool guessOledVariant(e_oled_chip chip, int w, int h, t_oled_variant& _v)
{
  bool found = false;
  for (const auto& v : c_Variants) {
    if (!sameCommandSet(v.chip, chip) || v.w < w || v.h < h) continue;
    if (!found || v.w * v.h < _v.w * _v.h) { _v = v; found = true; }
  }
  if (!found) _v = t_oled_variant{chip, max(1, min(1024, w)), max(1, min(1024, h))};
  return found;
}

void oledStart(t_oled& _oled, const t_oled_variant& v)
{
  _oled.variant    = v;
  _oled.writes.clear();
  _oled.snaps.clear();
  _oled.snap_every = max(4096, v.w * v.h);
  _oled.fb.assign(v.w * v.h, c_OledNoPixel);
  _oled.commands.clear();
  _oled.ram_writes.clear();
}

void oledWrite(t_oled& _oled, const t_oled_write& w)
{
  if (_oled.writes.size() % _oled.snap_every == 0) _oled.snaps.push_back(_oled.fb);
  _oled.writes.push_back(w);
  _oled.fb[w.x + w.y * _oled.variant.w] = w.rgb;
}

void oledForget(t_oled& _oled, uint64_t t)
{
  if (t == 0) return;
  size_t n = (size_t)oledWritesAt(_oled, t - 1); // writes before t
  size_t s = n / _oled.snap_every;
  if (s == 0) return;
  keepFrom(_oled.snaps, s);
  keepFrom(_oled.writes, s * _oled.snap_every);
  _oled.forgotten += (int64_t)(s * _oled.snap_every);
}

int oledWritesAt(const t_oled& oled, uint64_t t)
{
  auto I = upper_bound(oled.writes.begin(), oled.writes.end(), t,
    [](uint64_t t, const t_oled_write& w) { return t < w.time; });
  return (int)(I - oled.writes.begin());
}

void oledFramebuffer(const t_oled& oled, int n, vector<uint32_t>& _fb)
{
  const t_oled_variant& v = oled.variant;
  int s = min(n / oled.snap_every, (int)oled.snaps.size() - 1);
  // no snapshot: no write since the last one forgotten
  if (s < 0) { _fb = oled.fb; return; }
  _fb = oled.snaps[s];
  for (int i = s * oled.snap_every; i < n; ++i) {
    const t_oled_write& w = oled.writes[i];
    _fb[w.x + w.y * v.w] = w.rgb;
  }
}

// LLM assisted <end>
