// @sylefeb, UART simulated with the design, for silixel_silice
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

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>

#include "viewer_periph.h"
#include "viewer_style.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

// byte sent by the design on its TX line (8N1, LSB first)
typedef struct {
  uint64_t start;    // trace time of the start bit
  uint64_t time;     // trace time of the stop bit sample: the byte is received
  uint8_t  value;
  bool     framing;  // no stop bit
} t_uart_byte;

// UART of the host: receives the bytes of the design TX pin (uart_tx), and holds
// the design RX pin (uart_rx) idle (high)
// the bit period is given, or the shortest pulse of the TX line (bytes are
// decoded again when it shortens)
class Uart : public SimDevice
{
public:
  Uart(double period) : m_Fixed(period > 0), m_Period(period * 2.0) {}
  string name() const override { return "UART"; }
  bool   bind(SimPorts& io) override;
  void   cycle(SimPorts& io, bool clock_high) override;
  Peripheral *view() override;
  uint64_t historyBytes() const override
  { return m_Edges.capacity() * sizeof(t_edge) + m_Bytes.capacity() * sizeof(t_uart_byte); }
  void     forget(uint64_t t) override;

  const vector<t_uart_byte>& bytes() const { return m_Bytes; }
  // bytes forgotten before bytes()[0]
  int64_t forgotten()  const { return m_Forgotten; }
  // incremented when the bytes are decoded again or forgotten
  int     generation() const { return m_Generation; }
  // bit period in cycles, 0 if unknown
  double  period()     const { return m_Period / 2.0; }
  bool    fixed()      const { return m_Fixed; }
  string  pins()       const { return m_Pins; }
  bool    hasTx()      const { return m_Tx >= 0; }

private:
  typedef struct {
    uint64_t time;
    bool     level;   // after the edge
  } t_edge;

  string   m_Pins;
  int      m_Tx = -1, m_Rx = -1;
  bool     m_Fixed;
  double   m_Period;          // in trace time (half cycles), 0 if unknown
  uint64_t m_MinPulse = 0;    // shortest pulse, 0 if none
  bool     m_Idle  = false;   // the TX line was seen high
  bool     m_Level = true;
  vector<t_edge>      m_Edges;
  size_t   m_Next  = 0;       // first edge after the decoded bytes
  uint64_t m_Ready = UINT64_MAX; // time when the next byte can be decoded
  vector<t_uart_byte> m_Bytes;
  int64_t  m_Forgotten  = 0;
  int      m_Generation = 0;

  void decode(uint64_t now);
  void redecode(uint64_t now);
};

bool Uart::bind(SimPorts& io)
{
  m_Tx = io.find({"uart_tx", "out_uart_tx", "uart_txd", "ftdi_rxd"}, 1);
  m_Rx = io.find({"uart_rx", "in_uart_rx", "uart_rxd", "ftdi_txd"}, 1);
  if (m_Tx < 0 && m_Rx < 0) return false;
  m_Pins = (m_Tx >= 0 ? "tx" : "") + string(m_Tx >= 0 && m_Rx >= 0 ? "/" : "") + (m_Rx >= 0 ? "rx" : "");
  return true;
}

void Uart::cycle(SimPorts& io, bool clock_high)
{
  // nothing is sent to the design yet: RX idle
  if (m_Rx >= 0) io.set(m_Rx, 1);
  if (m_Tx < 0) return;
  uint64_t now   = io.time(clock_high);
  bool     level = io.get(m_Tx) & 1;
  if (!m_Idle) {
    // waits for the line to be idle (e.g. low during the reset)
    m_Idle  = level;
    m_Level = level;
    return;
  }
  if (level != m_Level) {
    m_Level = level;
    if (!m_Edges.empty() && !m_Fixed) {
      uint64_t pulse = now - m_Edges.back().time;
      if (m_MinPulse == 0 || pulse < m_MinPulse) {
        m_MinPulse = pulse;
        m_Period   = (double)pulse;
        m_Edges.push_back({now, level});
        redecode(now);
        return;
      }
    }
    m_Edges.push_back({now, level});
    if (m_Ready == UINT64_MAX) decode(now);
  }
  if (now >= m_Ready) decode(now);
}

// decodes the bytes whose stop bit is sampled at or before now
void Uart::decode(uint64_t now)
{
  m_Ready = UINT64_MAX;
  if (m_Period <= 0) return;
  while (m_Next < m_Edges.size()) {
    // start bit: a falling edge
    size_t i = m_Next;
    if (m_Edges[i].level) { ++m_Next; continue; }
    uint64_t t0   = m_Edges[i].time;
    uint64_t tend = t0 + (uint64_t)ceil(9.5 * m_Period);
    if (tend > now) { m_Ready = tend; return; }
    // samples the middle of the bits
    uint32_t bits = 0;
    size_t   j    = i;
    for (int k = 0; k < 10; ++k) {
      uint64_t ts = t0 + (uint64_t)floor((k + 0.5) * m_Period);
      while (j + 1 < m_Edges.size() && m_Edges[j + 1].time <= ts) ++j;
      bits |= (uint32_t)m_Edges[j].level << k;
    }
    if (bits & 1) {
      // glitch: not a start bit
      ++m_Next;
      continue;
    }
    t_uart_byte b;
    b.start   = t0;
    b.time    = tend;
    b.value   = (uint8_t)(bits >> 1);
    b.framing = !(bits >> 9);
    m_Bytes.push_back(b);
    // the next start bit follows the stop bit sample
    while (j < m_Edges.size() && m_Edges[j].time <= tend) ++j;
    m_Next = j;
  }
}

// decodes the recorded edges again, with a new bit period
void Uart::redecode(uint64_t now)
{
  m_Bytes.clear();
  m_Next = 0;
  ++m_Generation;
  decode(now);
}

// keeps the bytes received from t, and the edges from the first byte not decoded
void Uart::forget(uint64_t t)
{
  auto   B = lower_bound(m_Bytes.begin(), m_Bytes.end(), t,
                         [](const t_uart_byte& b, uint64_t t) { return b.time < t; });
  size_t k = (size_t)(B - m_Bytes.begin());
  if (k > 0) {
    keepFrom(m_Bytes, k);
    m_Forgotten += (int64_t)k;
    ++m_Generation;
  }
  // edges: the start bit of the first byte kept, or the edges not decoded yet
  size_t e = m_Next;
  if (!m_Bytes.empty()) {
    auto E = lower_bound(m_Edges.begin(), m_Edges.end(), m_Bytes.front().start,
                         [](const t_edge& e, uint64_t t) { return e.time < t; });
    e = min(e, (size_t)(E - m_Edges.begin()));
  }
  if (e > 0) {
    keepFrom(m_Edges, e);
    m_Next -= e;
  }
}

void createUart(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  _created.push_back(unique_ptr<SimDevice>(new Uart(opts.uart_period)));
}

// -----------------------------------------------------------------------------

// text received from the design
class PeriphUart : public Peripheral
{
public:
  PeriphUart(const Uart& uart) : m_Uart(uart) {}
  string name() const override { return "UART"; }
  void   decode() override { m_Follow = true; }
  void   refresh() override {} // bytes are recorded by the device
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;

private:
  const Uart&  m_Uart;
  bool         m_Hex    = false;
  bool         m_Follow = true;  // keeps the byte at the cursor in view
  int          m_Top    = 0;     // first row on screen
  int          m_PageH  = 1;
  // layout: first byte of each row
  vector<int>  m_Rows;
  int          m_LayW   = -1;
  bool         m_LayHex = false;
  int          m_LayGen = -1;
  size_t       m_LayN   = 0;

  int  atCursor(PeriphHost& host) const;
  int  rowOf(int byte) const;
  void layout(int w);
  // text of a byte at column x, and its width
  static string token(uint8_t v, int x, bool& _special);
};

Peripheral *Uart::view()
{
  return new PeriphUart(*this);
}

// last byte received at or before the cursor, -1 if none
int PeriphUart::atCursor(PeriphHost& host) const
{
  const auto& bs = m_Uart.bytes();
  auto I = upper_bound(bs.begin(), bs.end(), host.cursor(),
                       [](uint64_t t, const t_uart_byte& b) { return t < b.time; });
  return (int)(I - bs.begin()) - 1;
}

string PeriphUart::token(uint8_t v, int x, bool& _special)
{
  _special = false;
  if (v >= 0x20 && v < 0x7f) return string(1, (char)v);
  if (v == '\t') return string(8 - x % 8, ' ');
  if (v == '\r' || v == '\n') return "";
  char buf[8];
  snprintf(buf, sizeof(buf), "<%02x>", v);
  _special = true;
  return buf;
}

// rows of the bytes: text wrapped at the width (new line on \n), or 16 bytes per row
void PeriphUart::layout(int w)
{
  const auto& bs = m_Uart.bytes();
  int n = (int)bs.size();
  if (w != m_LayW || m_Hex != m_LayHex || m_Uart.generation() != m_LayGen) {
    m_Rows.assign(1, 0);
    m_LayW   = w;
    m_LayHex = m_Hex;
    m_LayGen = m_Uart.generation();
  } else if ((size_t)n == m_LayN) {
    return;
  }
  m_LayN = (size_t)n;
  if (m_Hex) {
    m_Rows.resize(1);
    for (int i = 16; i < n; i += 16) m_Rows.push_back(i);
    return;
  }
  // lays out the last row again, then the new bytes
  int x = 0;
  for (int i = m_Rows.back(); i < n; ++i) {
    bool   special;
    string t  = token(bs[i].value, x, special);
    int    tw = (int)t.size();
    if (x > 0 && x + tw > w) {
      m_Rows.push_back(i);
      x = 0;
      t  = token(bs[i].value, 0, special);
      tw = (int)t.size();
    }
    x += tw;
    if (bs[i].value == '\n') {
      m_Rows.push_back(i + 1);
      x = 0;
    }
  }
}

// row of a byte (the last row for the next byte)
int PeriphUart::rowOf(int byte) const
{
  auto I = upper_bound(m_Rows.begin(), m_Rows.end(), byte);
  return max(0, (int)(I - m_Rows.begin()) - 1);
}

string PeriphUart::info(PeriphHost& host)
{
  string s = "UART " + m_Uart.pins();
  if (!m_Uart.hasTx()) return s + " │ no tx pin";
  char buf[64];
  if (m_Uart.period() > 0) {
    snprintf(buf, sizeof(buf), " │ %.6g cycles/bit%s", m_Uart.period(), m_Uart.fixed() ? "" : " (detected)");
    s += buf;
  }
  s += " │ " + to_string(m_Uart.forgotten() + (int64_t)m_Uart.bytes().size()) + " bytes";
  int c = atCursor(host);
  if (c >= 0) {
    uint8_t v = m_Uart.bytes()[c].value;
    snprintf(buf, sizeof(buf), " │ #%lld at the cursor: %02x", (long long)(m_Uart.forgotten() + c), v);
    s += buf;
    if (v >= 0x20 && v < 0x7f) s += string(" '") + (char)v + "'";
  }
  return s;
}

string PeriphUart::help() const
{
  return string("↑↓ PgUp/Dn scroll  ←→ previous/next byte  Home/End first/last  f follow  x ") + (m_Hex ? "text" : "hex");
}

bool PeriphUart::key(int k, PeriphHost& host)
{
  const auto& bs = m_Uart.bytes();
  int n = (int)bs.size();
  int c = atCursor(host);
  switch (k) {
  case K_Up:   case 'k': m_Top = max(0, m_Top - 1); m_Follow = false; return true;
  case K_Down: case 'j': ++m_Top; m_Follow = false; return true;
  case K_PgUp: m_Top = max(0, m_Top - max(1, m_PageH - 1)); m_Follow = false; return true;
  case K_PgDn: m_Top += max(1, m_PageH - 1); m_Follow = false; return true;
  case K_Left:
    if (c > 0) host.moveCursor(bs[c - 1].time);
    m_Follow = true;
    return true;
  case K_Right:
    if (c + 1 < n) host.moveCursor(bs[c + 1].time);
    m_Follow = true;
    return true;
  case K_Home: case 'g':
    if (n > 0) host.moveCursor(bs[0].time);
    m_Follow = true;
    return true;
  case K_End:  case 'G':
    if (n > 0) host.moveCursor(bs[n - 1].time);
    m_Follow = true;
    return true;
  case 'f': m_Follow = true; return true;
  case 'x': m_Hex = !m_Hex; m_Follow = true; return true;
  default: return false;
  }
}

void PeriphUart::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  if (!m_Uart.hasTx()) {
    scr.put(2, y0 + 1, "no tx pin (uart_tx): nothing is received", c_DimFg, -1);
    return;
  }
  const auto& bs = m_Uart.bytes();
  int n = (int)bs.size();
  if (n == 0) {
    scr.put(2, y0 + 1, "nothing received", c_DimFg, -1);
    return;
  }
  // hex: index, 16 bytes (two groups of 8), characters
  const int xh = 12, xa = xh + 16 * 3 + 2;
  layout(m_Hex ? xa + 16 : scr.w);
  int h   = max(1, y1 - y0);
  m_PageH = h;
  int c   = atCursor(host);
  int nr  = (int)m_Rows.size();
  // follows the byte at the cursor: kept in view, at the bottom when moved
  if (m_Follow) {
    int r = rowOf(max(0, c));
    if (r < m_Top || r >= m_Top + h) m_Top = r - h + 1;
  }
  m_Top = max(0, min(m_Top, nr - h));
  // received at the cursor: normal, later: dim, at the cursor: highlighted
  auto colors = [&](int i, int16_t& _fg, int16_t& _bg) {
    _fg = bs[i].framing ? c_ErrorFg : (i <= c ? 252 : 240);
    _bg = i == c ? c_CursorBg : -1;
    if (i == c) _fg = c_CursorFg;
  };
  char buf[32];
  for (int r = 0; r < h && m_Top + r < nr; ++r) {
    int y  = y0 + r;
    int b0 = m_Rows[m_Top + r];
    int b1 = m_Top + r + 1 < nr ? m_Rows[m_Top + r + 1] : n;
    if (m_Hex) {
      snprintf(buf, sizeof(buf), "  %08llx", (unsigned long long)(m_Uart.forgotten() + b0));
      scr.put(0, y, buf, c_DimFg, -1);
      for (int i = b0; i < b1; ++i) {
        int16_t fg, bg;
        colors(i, fg, bg);
        uint8_t v = bs[i].value;
        int     x = xh + (i - b0) * 3 + (i - b0 >= 8 ? 1 : 0);
        snprintf(buf, sizeof(buf), "%02x", v);
        scr.put(x, y, buf, fg, bg);
        scr.putChar(xa + (i - b0), y, v >= 0x20 && v < 0x7f ? v : '.', fg, bg);
      }
      continue;
    }
    int x = 0;
    for (int i = b0; i < b1 && x < scr.w; ++i) {
      int16_t fg, bg;
      colors(i, fg, bg);
      bool   special;
      string t = token(bs[i].value, x, special);
      if (t.empty() && i == c) t = " "; // shows the cursor on \r, \n
      if (special && !bs[i].framing && i != c) fg = i <= c ? c_DimFg : 238;
      x = scr.put(x, y, t, fg, bg);
    }
  }
}

// LLM assisted <end>
