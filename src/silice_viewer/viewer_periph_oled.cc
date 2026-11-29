// @sylefeb, OLED peripheral of silixel_silice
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
#include <cstdio>

#include "viewer_periph.h"
#include "viewer_oled.h"
#include "viewer_spi.h"
#include "viewer_image.h"
#include "viewer_style.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

// OLED screen on an SPI link, decoded as the trace grows
class PeriphOLED : public Peripheral
{
public:
  PeriphOLED(const t_trace& trace, const t_spi& spi, const string& variant);
  string name() const override { return "OLED"; }
  void   decode() override;
  void   forget(uint64_t t) override;
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;
  bool   modal() const override { return m_Menu; }

private:
  const t_trace&   m_Trace;
  t_spi            m_Spi;
  t_oled           m_Oled;
  t_oled_variant   m_Variant;
  bool             m_Auto      = true;  // guessed (else from the command line or the menu)
  int              m_Zoom      = 1;
  bool             m_Transpose = false; // on top of the MADCTL exchange
  // pan of the zoomed view, in shown pixels, dropped when the cursor moves
  bool             m_Panned    = false;
  double           m_PanX      = 0, m_PanY = 0;
  uint64_t         m_PanCursor = 0;
  t_image_window   m_Shown;             // window of the last draw
  // controller before the first byte, and after the bytes fed
  OledController   m_Ctrl0, m_Ctrl;
  size_t           m_Fed       = 0;     // bytes fed to m_Ctrl
  size_t           m_Resets    = 0;     // resets applied to m_Ctrl
  size_t           m_Counted   = 0;     // bytes counted in m_RamSSD, m_RamST
  int64_t          m_RamSSD    = 0, m_RamST = 0; // write RAM commands of each command set
  // framebuffer at the cursor
  vector<uint32_t> m_FB;
  int              m_FBWrites  = -1;
  // variant menu
  bool             m_Menu      = false;
  int              m_MenuSel   = 0;
  vector<t_oled_variant> m_MenuItems;

  void run(const t_oled_variant& v);
  void feed();
  void guess();
  bool transposed() const { return m_Transpose != m_Ctrl.exchanged(); }
  bool panned(PeriphHost& host) const { return m_Panned && host.cursor() == m_PanCursor; }
  bool menuKey(int k);
  void pan(int dx, int dy, PeriphHost& host);
  void drawMenu(TermScreen& scr, int y0, int y1);
};

void detectOLED(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found)
{
  for (const char *prefix : {"oled_", "spiscreen_"}) {
    t_spi spi;
    if (findSpiPins(trace, prefix, spi)) _found.push_back(unique_ptr<Peripheral>(new PeriphOLED(trace, spi, opts.oled)));
  }
}

// -----------------------------------------------------------------------------

PeriphOLED::PeriphOLED(const t_trace& trace, const t_spi& spi, const string& variant)
  : m_Trace(trace), m_Spi(spi)
{
  string err;
  m_Variant = oledVariants().front();
  if (!variant.empty() && parseOledVariant(variant, m_Variant, err)) m_Auto = false;
  m_Ctrl0 = OledController(m_Variant);
  run(m_Variant);
}

// decodes the bytes received since the last call
void PeriphOLED::decode()
{
  decodeSpi(m_Trace, m_Spi);
  if (m_Auto) guess(); // runs the new bytes
  feed();
}

// the bytes before t are forgotten with the trace
void PeriphOLED::forget(uint64_t t)
{
  decode();
  /// controller before the first byte kept
  size_t k = lower_bound(m_Spi.bytes.begin(), m_Spi.bytes.end(), t,
    [](const t_spi_byte& b, uint64_t t) { return b.time < t; }) - m_Spi.bytes.begin();
  size_t r = 0;
  for (size_t i = 0; i < k; ++i) {
    const t_spi_byte& b = m_Spi.bytes[i];
    for (; r < m_Spi.resets.size() && m_Spi.resets[r] <= b.time; ++r) m_Ctrl0.reset();
    bool         ram_write;
    t_oled_write w;
    m_Ctrl0.byte(b.byte, b.dc, ram_write, w);
  }
  for (; r < m_Spi.resets.size() && m_Spi.resets[r] < t; ++r) m_Ctrl0.reset();
  // all the bytes are fed: the resets after the last one apply now
  for (; m_Resets < r; ++m_Resets) m_Ctrl.reset();
  /// forgets
  keepFrom(m_Spi.bytes, k);
  keepFrom(m_Spi.resets, r);
  m_Fed     -= k;
  m_Resets  -= r;
  m_Counted -= min(m_Counted, k);
  for (vector<int> *v : {&m_Oled.commands, &m_Oled.ram_writes}) {
    size_t n = lower_bound(v->begin(), v->end(), (int)k) - v->begin();
    keepFrom(*v, n);
    for (int& i : *v) i -= (int)k;
  }
  oledForget(m_Oled, t);
  m_FBWrites = -1;
}

// runs the controller of the variant on the bytes, from the first one
void PeriphOLED::run(const t_oled_variant& v)
{
  m_Variant = v;
  m_Ctrl0.setVariant(v);
  m_Ctrl    = m_Ctrl0;
  m_Fed     = 0;
  m_Resets  = 0;
  int64_t forgotten = m_Oled.forgotten;
  oledStart(m_Oled, v);
  m_Oled.forgotten = forgotten;
  m_FBWrites = -1;
  feed();
}

// feeds the controller with the bytes not yet fed
void PeriphOLED::feed()
{
  for (; m_Fed < m_Spi.bytes.size(); ++m_Fed) {
    const t_spi_byte& b = m_Spi.bytes[m_Fed];
    // resets before the byte
    for (; m_Resets < m_Spi.resets.size() && m_Spi.resets[m_Resets] <= b.time; ++m_Resets) m_Ctrl.reset();
    if (!b.dc) m_Oled.commands.push_back((int)m_Fed);
    bool         ram_write;
    t_oled_write w;
    if (m_Ctrl.byte(b.byte, b.dc, ram_write, w)) {
      w.time = b.time;
      oledWrite(m_Oled, w);
    }
    if (ram_write) m_Oled.ram_writes.push_back((int)m_Fed);
  }
  m_FBWrites = -1;
}

// guesses the variant: command set from the write RAM commands, resolution
// from the frame memory addressed; runs the bytes again on a change
void PeriphOLED::guess()
{
  for (; m_Counted < m_Spi.bytes.size(); ++m_Counted) {
    const t_spi_byte& b = m_Spi.bytes[m_Counted];
    if (b.dc) continue;
    if (b.byte == 0x5C) ++m_RamSSD;
    if (b.byte == 0x2C) ++m_RamST;
  }
  e_oled_chip chip = m_RamSSD >= m_RamST ? e_SSD1351 : e_ST7789;
  if (!sameCommandSet(chip, m_Variant.chip)) {
    t_oled_variant v;
    guessOledVariant(chip, 1, 1, v);
    run(v);
  }
  feed();
  t_oled_variant v;
  guessOledVariant(chip, m_Ctrl.usedW(), m_Ctrl.usedH(), v);
  if (!sameVariant(v, m_Variant)) run(v);
}

// time of the next (d=1) or previous (d=-1) element of a sorted list strictly after (before) t
template <typename T, typename F>
static bool stepTo(const vector<T>& v, uint64_t t, int d, F time, uint64_t& _to)
{
  auto less = [&](const T& e, uint64_t t) { return time(e) < t; };
  if (d > 0) {
    auto I = upper_bound(v.begin(), v.end(), t, [&](uint64_t t, const T& e) { return t < time(e); });
    if (I == v.end()) return false;
    _to = time(*I);
  } else {
    auto I = lower_bound(v.begin(), v.end(), t, less);
    if (I == v.begin()) return false;
    _to = time(*(--I));
  }
  return true;
}

string PeriphOLED::info(PeriphHost& host)
{
  string s = "OLED " + oledVariantName(m_Variant) + (m_Auto ? " (auto)" : "");
  if (m_Ctrl.exchanged()) s += " │ MADCTL MV";
  uint64_t t = host.cursor();
  int n = oledWritesAt(m_Oled, t);
  if (n > 0) {
    const t_oled_write& w = m_Oled.writes[n - 1];
    s += " │ pixel " + to_string(m_Oled.forgotten + n - 1) + " x=" + to_string(w.x) + " y=" + to_string(w.y);
  }
  // last command
  auto C = upper_bound(m_Oled.commands.begin(), m_Oled.commands.end(), t,
    [&](uint64_t t, int i) { return t < m_Spi.bytes[i].time; });
  if (C != m_Oled.commands.begin()) {
    uint8_t cmd = m_Spi.bytes[*(C - 1)].byte;
    char hex[8];
    snprintf(hex, sizeof(hex), "%02x", cmd);
    string cname = oledCommandName(m_Variant.chip, cmd);
    s += " │ cmd " + string(hex) + (cname.empty() ? "" : " " + cname);
  }
  if (m_Spi.resn >= 0) {
    const t_changes& c = m_Trace.changes[m_Trace.vars[m_Spi.resn].handle];
    int i = changeAt(c, t);
    if (i >= 0 && !c.xz[i] && (c.values[i] & 1) == 0) s += " │ reset";
  }
  if (m_Zoom > 1)   s += " │ zoom ×" + to_string(m_Zoom) + (panned(host) ? " panned" : "");
  if (transposed()) s += " │ shown " + to_string(m_Variant.h) + "x" + to_string(m_Variant.w) + " (transposed)";
  return s;
}

string PeriphOLED::help() const
{
  if (m_Menu) return "↑↓ select  ⏎ apply (reruns the screen from the start)  m/q close";
  if (m_Zoom > 1) return "←→↑↓ pan  [] command  PgUp/Dn RAM write  ⇧←→/h l cycle  +- zoom  0 fit  t transpose  m screen";
  return "←→ pixel  [] command  PgUp/Dn RAM write  ⇧←→/h l cycle  +- zoom  0 fit  t transpose  m screen";
}

// moves the center of the zoomed view by an eighth of the window
void PeriphOLED::pan(int dx, int dy, PeriphHost& host)
{
  if (!panned(host)) {
    m_PanX = m_Shown.x + m_Shown.w / 2;
    m_PanY = m_Shown.y + m_Shown.h / 2;
  }
  m_PanX     += dx * max(1.0, floor(m_Shown.w / 8));
  m_PanY     += dy * max(1.0, floor(m_Shown.h / 8));
  m_Panned    = true;
  m_PanCursor = host.cursor();
}

bool PeriphOLED::key(int k, PeriphHost& host)
{
  if (m_Menu) return menuKey(k);
  uint64_t t = host.cursor(), to = 0;
  bool     found = false;
  auto byte_time  = [&](int i) { return m_Spi.bytes[i].time; };
  auto write_time = [](const t_oled_write& w) { return w.time; };
  // zoomed, the arrows pan
  if (m_Zoom > 1) {
    switch (k) {
    case K_Right: pan( 1, 0, host); return true;
    case K_Left:  pan(-1, 0, host); return true;
    case K_Down: case 'j': pan(0,  1, host); return true;
    case K_Up:   case 'k': pan(0, -1, host); return true;
    default: break;
    }
  }
  switch (k) {
  case K_Right: found = stepTo(m_Oled.writes, t,  1, write_time, to); break;
  case K_Left:  found = stepTo(m_Oled.writes, t, -1, write_time, to); break;
  case ']': found = stepTo(m_Oled.commands, t,  1, byte_time, to); break;
  case '[': found = stepTo(m_Oled.commands, t, -1, byte_time, to); break;
  case K_Down: case 'j': case K_Up: case 'k': return true; // nothing to pan
  case K_PgDn: found = stepTo(m_Oled.ram_writes, t,  1, byte_time, to); break;
  case K_PgUp: found = stepTo(m_Oled.ram_writes, t, -1, byte_time, to); break;
  case '+': case '=': case 'z': m_Zoom = min(64, m_Zoom * 2); return true;
  case '-': case '_': case 'Z': m_Zoom = max(1, m_Zoom / 2); m_Panned &= m_Zoom > 1; return true;
  case '0': m_Zoom = 1; m_Panned = false; return true;
  case 't': m_Transpose = !m_Transpose; m_Panned = false; return true;
  case 'm': {
    m_MenuItems = oledVariants();
    auto I = find_if(m_MenuItems.begin(), m_MenuItems.end(),
      [&](const t_oled_variant& v) { return sameVariant(v, m_Variant); });
    if (I == m_MenuItems.end()) { m_MenuItems.push_back(m_Variant); I = m_MenuItems.end() - 1; }
    m_MenuSel = (int)(I - m_MenuItems.begin());
    m_Menu    = true;
    return true; }
  default: return false;
  }
  if (found) host.moveCursor(to);
  return true;
}

// the menu takes all the keys
bool PeriphOLED::menuKey(int k)
{
  int n = (int)m_MenuItems.size();
  switch (k) {
  case K_Up:   case 'k': m_MenuSel = (m_MenuSel + n - 1) % n; break;
  case K_Down: case 'j': m_MenuSel = (m_MenuSel + 1) % n; break;
  case K_Enter: case ' ':
    if (!sameVariant(m_MenuItems[m_MenuSel], m_Variant)) {
      run(m_MenuItems[m_MenuSel]);
      m_Auto   = false;
      m_Panned = false;
    }
    m_Menu = false;
    break;
  case 'm': case 'q': m_Menu = false; break;
  default: break;
  }
  return true;
}

// -----------------------------------------------------------------------------

// screen at the cursor, the beam on the last pixel written
void PeriphOLED::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  const t_oled_variant& V  = m_Oled.variant;
  bool                  tr = transposed();
  if (m_Spi.bytes.empty() && m_Oled.writes.empty() && m_Oled.forgotten == 0) {
    scr.put(2, y0 + 1, "no byte sent to the screen (" + m_Spi.prefix + "clk, mosi, dc, csn, resn)", c_ErrorFg, -1);
  } else {
    int n = oledWritesAt(m_Oled, host.cursor());
    if (n != m_FBWrites) {
      oledFramebuffer(m_Oled, n, m_FB);
      m_FBWrites = n;
    }
    t_image_view view;
    view.w    = tr ? V.h : V.w;
    view.h    = tr ? V.w : V.h;
    view.zoom = m_Zoom;
    view.beam = n > 0;
    m_Panned    = panned(host);
    view.panned = m_Panned;
    view.cx     = m_PanX;
    view.cy     = m_PanY;
    if (n > 0) {
      const t_oled_write& w = m_Oled.writes[n - 1];
      view.bx = tr ? w.y : w.x;
      view.by = tr ? w.x : w.y;
    }
    m_Shown = drawImage(scr, y0, y1, view, [&](int x, int y) -> int64_t {
      uint32_t c = tr ? m_FB[y + x * V.w] : m_FB[x + y * V.w];
      return c == c_OledNoPixel ? -1 : (int64_t)c;
    });
    // pan center within the edges
    if (m_Panned) {
      m_PanX = m_Shown.x + m_Shown.w / 2;
      m_PanY = m_Shown.y + m_Shown.h / 2;
    }
  }
  if (m_Menu) drawMenu(scr, y0, y1);
}

void PeriphOLED::drawMenu(TermScreen& scr, int y0, int y1)
{
  const string title = " OLED screen ";
  int n  = (int)m_MenuItems.size();
  int bw = (int)title.size() + 4;
  for (const auto& v : m_MenuItems) bw = max(bw, (int)oledVariantName(v).size() + 6);
  int bh = n + 2;
  int bx = max(0, (scr.w - bw) / 2), by = max(y0, y0 + (y1 - y0 - bh) / 2);
  for (int r = 0; r < bh && by + r < y1; ++r) {
    int y = by + r;
    scr.fill(bx, min(scr.w, bx + bw), y, ' ', c_StatusFg, c_StatusBg);
    if (r == 0) {
      scr.put(bx + 2, y, title, c_TitleFg, c_TitleBg, A_Bold);
    } else if (r <= n) {
      int  i   = r - 1;
      bool sel = i == m_MenuSel;
      bool cur = sameVariant(m_MenuItems[i], m_Variant);
      if (sel) scr.fill(bx + 1, min(scr.w, bx + bw - 1), y, ' ', c_StatusFg, c_SelBg);
      scr.put(bx + 2, y, (cur ? "● " : "  ") + oledVariantName(m_MenuItems[i]),
        sel ? c_TitleFg : c_StatusFg, sel ? c_SelBg : c_StatusBg, sel ? A_Bold : 0);
    }
  }
}

// LLM assisted <end>
