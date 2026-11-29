// @sylefeb, user interface of silixel_silice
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
#include <fstream>
#include <algorithm>
#include <chrono>

#include "viewer_ui.h"
#include "viewer_style.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

static int16_t roleColor(e_role r)
{
  switch (r) {
  case e_Clock:  return 51;
  case e_Reset:  return 25;
  case e_Input:  return 114;
  case e_Output: return 221;
  case e_Line:   return 177;
  default:       return 252;
  }
}

static const char *roleGlyph(e_role r)
{
  switch (r) {
  case e_Clock:  return "∿";
  case e_Reset:  return "↺";
  case e_Input:  return "→";
  case e_Output: return "←";
  case e_Line:   return "≡";
  default:       return "·";
  }
}

static string fileName(const string& path)
{
  size_t slash = path.find_last_of("/\\");
  return slash == string::npos ? path : path.substr(slash + 1);
}

// -----------------------------------------------------------------------------

Viewer::Viewer(t_trace& trace, const t_periph_options& opts) : m_Trace(trace)
{
  m_Expanded.assign(m_Trace.scopes.size(), true);
  m_Radix.resize(m_Trace.vars.size());
  for (int v = 0; v < (int)m_Trace.vars.size(); ++v) {
    const t_var& var = m_Trace.vars[v];
    m_Radix[v] = var.role == e_Line ? e_Dec : var.width <= 8 ? e_Bin : e_Hex;
  }
  // cursor at the end, following the last cycle
  m_Cursor = m_Trace.t_end;
  m_TLeft  = (double)m_Trace.t_start;
  m_TEndSeen = m_Trace.t_end;
  buildRows();
  detectPeripherals(m_Trace, opts, m_Periphs);
  m_Decoded.assign(m_Periphs.size(), false);
  m_Leds = findTopPort(m_Trace, {"leds", "out_leds", "led", "out_led", "o_leds", "o_led"});
  // select the first variable
  for (int r = 0; r < (int)m_Rows.size(); ++r) {
    if (m_Rows[r].var >= 0) { m_Sel = r; break; }
  }
}

void Viewer::buildScopeRows(int scope)
{
  const t_scope& s = m_Trace.scopes[scope];
  if (scope != 0) {
    m_Rows.push_back(t_row{scope, -1});
    if (!m_Expanded[scope]) return;
  }
  for (int v : s.vars) {
    // FSM states are shown through their line var
    if (m_Trace.vars[v].role == e_File || m_Trace.vars[v].role == e_State) continue;
    m_Rows.push_back(t_row{scope, v});
  }
  for (int c : s.children) buildScopeRows(c);
}

void Viewer::buildRows()
{
  m_Rows.clear();
  buildScopeRows(0);
  m_Sel = max(0, min(m_Sel, (int)m_Rows.size() - 1));
}

// -----------------------------------------------------------------------------

int Viewer::cycleAt(uint64_t t)
{
  const auto& pe = m_Trace.posedges;
  return (int)(upper_bound(pe.begin(), pe.end(), t) - pe.begin()) - 1;
}

int Viewer::timeToCol(uint64_t t)
{
  return (int)floor(((double)t - m_TLeft) / m_Tpc);
}

void Viewer::scrollToCursor()
{
  if (m_WaveW <= 0) return;
  int margin = min(4, m_WaveW / 8);
  int col    = timeToCol(m_Cursor);
  if (col < margin) {
    m_TLeft = (double)m_Cursor - margin * m_Tpc;
  } else if (col > m_WaveW - 1 - margin) {
    m_TLeft = (double)m_Cursor - (m_WaveW - 1 - margin) * m_Tpc;
  }
  m_TLeft = max(m_TLeft, (double)m_Trace.t_start);
}

void Viewer::moveCursor(uint64_t t)
{
  m_Cursor = max(m_Trace.t_start, min(m_Trace.t_end, t));
  scrollToCursor();
}

// zoomed in, a time unit spans a whole number of columns
static double snapTpc(double tpc)
{
  return tpc < 1.0 ? 1.0 / max(1.0, floor(1.0 / tpc + 0.5)) : tpc;
}

// view of (about) 16 cycles of the design clock
void Viewer::defaultZoom()
{
  const auto& pe = m_Trace.posedges;
  double span;
  if (pe.size() >= 2) {
    int k = min(16, (int)pe.size() - 1);
    span  = (double)(pe[k] - pe[0]) / k * 16.0;
  } else {
    span  = min(32.0, (double)(m_Trace.t_end - m_Trace.t_start + 1));
  }
  m_Tpc   = snapTpc(max(span, 1.0) / max(1, m_WaveW));
  m_TLeft = (double)m_Trace.t_start;
  scrollToCursor();
}

void Viewer::fitZoom()
{
  m_Tpc   = (double)(m_Trace.t_end - m_Trace.t_start + 1) / max(1, m_WaveW);
  m_TLeft = (double)m_Trace.t_start;
}

// zooms keeping the cursor column
void Viewer::zoom(double factor)
{
  double max_tpc = 2.0 * (double)(m_Trace.t_end - m_Trace.t_start + 1) / max(1, m_WaveW);
  double tpc     = snapTpc(max(1.0 / 64.0, min(max(max_tpc, 1.0 / 64.0), m_Tpc * factor)));
  double col     = floor(((double)m_Cursor - m_TLeft) / m_Tpc);
  m_Tpc   = tpc;
  m_TLeft = max((double)m_Trace.t_start, (double)m_Cursor - col * m_Tpc);
  scrollToCursor();
}

// next (previous) change of the selected variable, or of the variables of the selected scope
bool Viewer::nextEvent(bool forward, uint64_t& _t)
{
  if (m_Rows.empty()) return false;
  const t_row& row = m_Rows[m_Sel];
  vector<int> vars;
  if (row.var >= 0) {
    vars.push_back(row.var);
  } else {
    for (int v : m_Trace.scopes[row.scope].vars) {
      if (m_Trace.vars[v].role != e_Clock) vars.push_back(v);
    }
  }
  bool found = false;
  for (int v : vars) {
    const t_changes& c = m_Trace.changes[m_Trace.vars[v].handle];
    uint64_t t;
    if (forward ? nextChange(c, m_Cursor, t) : prevChange(c, m_Cursor, t)) {
      if (!found || (forward ? t < _t : t > _t)) _t = t;
      found = true;
    }
  }
  return found;
}

int Viewer::lineVar(int var)
{
  if (var < 0) return -1;
  const t_var& v = m_Trace.vars[var];
  return v.role == e_Line ? var : -1;
}

void Viewer::addPeripheral(unique_ptr<Peripheral> p)
{
  m_Periphs.push_back(move(p));
  m_Decoded.push_back(false);
}

// -----------------------------------------------------------------------------

static double seconds()
{
  return chrono::duration<double>(chrono::steady_clock::now().time_since_epoch()).count();
}

void Viewer::traceExtended(bool final)
{
  // a cursor at the end follows the end
  bool follow = m_Cursor >= m_TEndSeen;
  extendTrace(m_Trace, m_TEndSeen);
  m_TEndSeen = m_Trace.t_end;
  if (follow) moveCursor(m_Trace.t_end);
  m_Decoded.assign(m_Periphs.size(), false);
  if (m_View < 0) return;
  Peripheral& p = *m_Periphs[m_View];
  if (final) {
    p.decode();
    m_Decoded[m_View] = true;
  } else if (seconds() - m_DecodeAt > max(0.5, 4.0 * m_DecodeDur)) {
    // while running, decodes taking at most a fifth of the time
    double t0  = seconds();
    p.refresh();
    m_DecodeAt  = seconds();
    m_DecodeDur = m_DecodeAt - t0;
  }
}

static string megabytes(uint64_t n)
{
  return to_string((n + (1 << 19)) >> 20) + " MB";
}

void Viewer::startRun(int n, int cycle, uint64_t mem_budget, bool paused)
{
  m_RunLength = n;
  m_SimCycle  = cycle;
  m_MemBudget = mem_budget;
  if (paused) {
    // cursor on the first posedge, where the traced values start
    moveCursor(m_Trace.posedges.empty() ? m_Trace.t_start : m_Trace.posedges.front());
    m_Message = "paused at cycle " + to_string(m_SimCycle) + ", c to run, C to run n cycles";
  } else {
    resumeRun(-1);
  }
}

void Viewer::ran(int n, int cycle, uint64_t mem_bytes)
{
  m_SimCycle = cycle;
  m_MemBytes = mem_bytes;
  if (m_RunLeft > 0) m_RunLeft = max<int64_t>(0, m_RunLeft - n);
  if (m_RunLeft == 0) pauseRun();
  else                traceExtended(false);
}

void Viewer::forget(uint64_t t)
{
  for (auto& p : m_Periphs) p->forget(t);
}

void Viewer::forgot()
{
  m_Cursor = max(m_Cursor, m_Trace.t_start);
  m_TLeft  = max(m_TLeft, (double)m_Trace.t_start);
  m_Decoded.assign(m_Periphs.size(), false);
  m_Message = "memory budget reached, the trace starts at cycle " + to_string(m_Trace.cycle0);
}

// runs n cycles (< 0 without limit)
void Viewer::resumeRun(int64_t n)
{
  m_RunLeft = n;
}

void Viewer::pauseRun()
{
  m_RunLeft = 0;
  traceExtended(true);
  m_Message = "paused at cycle " + to_string(m_SimCycle);
}

// digits, Backspace, Enter to confirm, any other key cancels
void Viewer::editRunKey(int k)
{
  if (k >= '0' && k <= '9') {
    if (m_EditText.size() < 9) m_EditText += (char)k;
  } else if (k == K_Backspace) {
    if (!m_EditText.empty()) m_EditText.pop_back();
  } else if (k == K_Enter) {
    int n = atoi(m_EditText.c_str());
    if (n > 0) m_RunLength = n;
    m_EditRun = false;
    resumeRun(m_RunLength);
  } else {
    m_EditRun = false;
  }
}

bool Viewer::key(int k)
{
  m_Message.clear();
  if (m_EditRun) {
    editRunKey(k);
    return true;
  }
  if (m_View >= 0 && m_Periphs[m_View]->modal()) {
    m_Periphs[m_View]->key(k, *this);
    return true;
  }
  if (k == 'v' || k == 'V') {
    if (m_Periphs.empty()) m_Message = "no peripheral detected (VGA, HDMI, OLED, flash, PSRAM, SDRAM, UART)";
    else                   cycleView(k == 'v' ? 1 : -1);
    return true;
  }
  if (k == 'c' && m_RunLength > 0) {
    if (m_RunLeft != 0) pauseRun();
    else                resumeRun(-1);
    return true;
  }
  if (k == 'C' && m_RunLength > 0) {
    m_EditRun  = true;
    m_EditText.clear();
    return true;
  }
  if (m_View >= 0 && m_Periphs[m_View]->key(k, *this)) return true;
  if (m_Rows.empty()) return k != 'q' && k != 'Q' && k != 3;
  const t_row& row = m_Rows[m_Sel];
  uint64_t t;
  switch (k) {
  case 'q': case 'Q': case 3:
    return false;
  case K_Up:   case 'k': m_Sel = max(0, m_Sel - 1); break;
  case K_Down: case 'j': m_Sel = min((int)m_Rows.size() - 1, m_Sel + 1); break;
  case K_ShiftUp:   m_Sel = max(0, m_Sel - max(1, m_ListH - 1)); break;
  case K_ShiftDown: m_Sel = min((int)m_Rows.size() - 1, m_Sel + max(1, m_ListH - 1)); break;
  case K_Right:
    if (nextEvent(true, t))  moveCursor(t);
    break;
  case K_Left:
    if (nextEvent(false, t)) moveCursor(t);
    break;
  case K_ShiftRight: case K_CtrlRight: case 'l': {
    const auto& pe = m_Trace.posedges;
    auto I = upper_bound(pe.begin(), pe.end(), m_Cursor);
    moveCursor(I != pe.end() ? *I : m_Cursor + 1);
    break; }
  case K_ShiftLeft: case K_CtrlLeft: case 'h': {
    const auto& pe = m_Trace.posedges;
    auto I = lower_bound(pe.begin(), pe.end(), m_Cursor);
    if (I != pe.begin()) moveCursor(*(--I));
    else if (pe.empty() && m_Cursor > m_Trace.t_start) moveCursor(m_Cursor - 1);
    break; }
  case K_PgDn: {
    double page = m_WaveW * m_Tpc;
    m_TLeft += page;
    m_Cursor = min(m_Trace.t_end, (uint64_t)((double)m_Cursor + page));
    scrollToCursor();
    break; }
  case K_PgUp: {
    double page = m_WaveW * m_Tpc;
    m_TLeft  = max((double)m_Trace.t_start, m_TLeft - page);
    m_Cursor = (double)m_Cursor - page < (double)m_Trace.t_start ? m_Trace.t_start
             : (uint64_t)((double)m_Cursor - page);
    scrollToCursor();
    break; }
  case K_Home: case 'g': moveCursor(m_Trace.t_start); break;
  case K_End:  case 'G': moveCursor(m_Trace.t_end); break;
  case '+': case '=': case 'z': zoom(0.5); break;
  case '-': case '_': case 'Z': zoom(2.0); break;
  case '0': defaultZoom(); break;
  case 'f': fitZoom(); break;
  case K_Enter: case ' ': {
    int scope = row.scope;
    if (scope == 0) break;
    m_Expanded[scope] = !m_Expanded[scope];
    buildRows();
    for (int r = 0; r < (int)m_Rows.size(); ++r) {
      if (m_Rows[r].scope == scope && m_Rows[r].var < 0) { m_Sel = r; break; }
    }
    break; }
  case 'r':
    if (row.var >= 0) {
      m_Radix[row.var] = (e_radix)((m_Radix[row.var] + 1) % 3);
    } else {
      for (int v : m_Trace.scopes[row.scope].vars) m_Radix[v] = (e_radix)((m_Radix[v] + 1) % 3);
    }
    break;
  case 'R': {
    e_radix next = (e_radix)(((row.var >= 0 ? m_Radix[row.var] : e_Hex) + 1) % 3);
    for (int v = 0; v < (int)m_Trace.vars.size(); ++v) {
      if (m_Trace.vars[v].width > 1) m_Radix[v] = next;
    }
    break; }
  default:
    break;
  }
  return true;
}

// -----------------------------------------------------------------------------

void Viewer::drawWave(TermScreen& scr, int x0, int y, int var, int16_t fg, int16_t bg)
{
  const t_var&     v = m_Trace.vars[var];
  const t_changes& c = m_Trace.changes[v.handle];
  bool single = v.width == 1 && c.narrow;
  // per column: change count, value index
  vector<int> nchg(m_WaveW, 0), vidx(m_WaveW, -1);
  for (int col = 0; col < m_WaveW; ++col) {
    double a = m_TLeft + col * m_Tpc;
    double b = m_TLeft + (col + 1) * m_Tpc;
    if (a > (double)m_Trace.t_end) { vidx[col] = -2; continue; }
    uint64_t ia = (uint64_t)ceil(max(a, 0.0));
    uint64_t ib = (uint64_t)ceil(max(b, 0.0));
    int lo = changeFrom(c, ia);
    int hi = changeFrom(c, ib);
    nchg[col] = hi - lo;
    int before = lo - 1, after = hi - 1;
    if (after < 0) continue;
    uint32_t ch;
    if (nchg[col] == 0 || before < 0) {
      // level
      int i = nchg[col] == 0 ? before : after;
      nchg[col] = 0;
      vidx[col] = i;
      if (single) ch = c.xz[i] ? 0x2591 /*░*/ : (c.values[i] & 1) ? 0x2594 /*▔*/ : 0x2581 /*▁*/;
      else        ch = 0x2500; /*─*/
    } else if (nchg[col] == 1) {
      vidx[col] = after;
      if (single) {
        bool x = c.xz[before] || c.xz[after];
        ch = x ? 0x2573 /*╳*/ : (c.values[after] & 1) ? 0x2571 /*╱*/ : 0x2572 /*╲*/;
      } else {
        ch = 0x2502; /*│*/
      }
    } else {
      vidx[col] = after;
      ch = 0x2592; /*▒*/
    }
    scr.putChar(x0 + col, y, ch, fg, bg, single || ch != 0x2500 ? 0 : A_Dim);
  }
  if (single) return;
  // values written over the segments
  int col = 0;
  while (col < m_WaveW) {
    if (nchg[col] != 0 || vidx[col] < 0) { ++col; continue; }
    int s = col, i = vidx[col];
    while (col < m_WaveW && nchg[col] == 0 && vidx[col] == i) ++col;
    int    len  = col - s;
    string text = formatValue(c, i, v.width, m_Radix[var]);
    int    tl   = utf8Length(text);
    if (tl <= len) {
      scr.put(x0 + s, y, text, fg, bg, 0, x0 + col);
    } else if (len >= 3) {
      scr.put(x0 + s, y, text.substr(0, len - 1) + "…", fg, bg, 0, x0 + col);
    }
  }
}

void Viewer::drawRuler(TermScreen& scr, int x0, int y)
{
  scr.fill(x0, x0 + m_WaveW, y, 0x2500, c_RulerFg, -1);
  const auto& pe = m_Trace.posedges;
  double t_right = m_TLeft + m_WaveW * m_Tpc;
  if (pe.size() >= 2) {
    double period = (double)(pe.back() - pe.front()) / (double)(pe.size() - 1);
    double cpc    = period / m_Tpc; // columns per cycle
    int    digits = (int)to_string(m_Trace.cycle0 + (int64_t)pe.size()).size();
    int    step   = 1;
    const int steps[] = {1, 2, 5};
    for (int m = 1, k = 0; step * cpc < digits + 2; ++k) {
      step = steps[k % 3] * m;
      if (k % 3 == 2) m *= 10;
    }
    int first = max(0, cycleAt((uint64_t)max(0.0, m_TLeft)));
    // minor ticks, then labeled ticks over them
    for (int pass = 0; pass < 2; ++pass) {
      for (int cy = first; cy < (int)pe.size() && (double)pe[cy] < t_right; ++cy) {
        int col = timeToCol(pe[cy]);
        if (col < 0 || col >= m_WaveW) continue;
        int64_t cycle = m_Trace.cycle0 + cy;
        if (pass == 1 && cycle % step == 0) {
          scr.putChar(x0 + col, y, 0x2575 /*╵*/, c_RulerFg, -1);
          scr.put(x0 + col + 1, y, to_string(cycle), c_DimFg, -1, 0, x0 + m_WaveW);
        } else if (pass == 0 && cpc >= 2) {
          scr.putChar(x0 + col, y, 0x2575 /*╵*/, c_RulerFg, -1, A_Dim);
        }
      }
    }
  } else {
    // no clock: times
    int step = max(1, (int)ceil(m_Tpc * 10));
    for (uint64_t t = (uint64_t)ceil(m_TLeft / step) * step; (double)t < t_right; t += step) {
      int col = timeToCol(t);
      if (col < 0 || col >= m_WaveW) continue;
      scr.putChar(x0 + col, y, 0x2575, c_RulerFg, -1);
      scr.put(x0 + col + 1, y, to_string(t), c_DimFg, -1, 0, x0 + m_WaveW);
    }
  }
  int cc = timeToCol(m_Cursor);
  if (cc >= 0 && cc < m_WaveW) scr.putChar(x0 + cc, y, 0x25bc /*▼*/, c_CursorFg, -1);
}

// board LEDs at the cursor, MSB on the left
void Viewer::drawLeds(TermScreen& scr, int y)
{
  const t_var&     v = m_Trace.vars[m_Leds];
  const t_changes& c = m_Trace.changes[v.handle];
  int      i     = changeAt(c, m_Cursor);
  bool     known = i >= 0 && !c.xz[i];
  uint64_t bits  = known ? c.values[i] : 0;
  scr.fill(0, scr.w, y, ' ', c_StatusFg, c_BoardBg);
  int x = scr.put(1, y, v.name, roleColor(v.role), c_BoardBg, A_Bold) + 2;
  string msb = v.width > 1 ? to_string(v.width - 1) + " " : "";
  string lsb = v.width > 1 ? " 0" : "";
  string val = known ? "  0x" + formatValue(c, i, v.width, e_Hex) : "";
  // per LED: glow, light, glow and a space, narrower if the screen is
  int room   = scr.w - x - utf8Length(msb + lsb + val);
  int stride = room >= 4 * v.width ? 4 : room >= 2 * v.width ? 2 : 1;
  x = scr.put(x, y, msb, c_DimFg, c_BoardBg);
  for (int b = v.width - 1; b >= 0 && x + stride <= scr.w; --b) {
    int  cx  = stride == 4 ? x + 1 : x;
    bool lit = known && ((bits >> b) & 1);
    if (!known) {
      scr.putChar(cx, y, 0x25cc /*◌*/, c_DimFg, c_BoardBg);
    } else if (lit) {
      scr.putChar(cx, y, 0x25cf /*●*/, c_LedCore, c_LedLight, A_Bold);
      if (stride == 4) {
        scr.putChar(cx - 1, y, 0x2590 /*▐*/, c_LedGlow, c_BoardBg);
        scr.putChar(cx + 1, y, 0x258c /*▌*/, c_LedGlow, c_BoardBg);
      }
    } else {
      scr.putChar(cx, y, 0x25cf /*●*/, c_LedOff, c_BoardBg);
    }
    x += stride;
  }
  x = scr.put(x - (stride > 1 ? 1 : 0), y, lsb, c_DimFg, c_BoardBg);
  scr.put(x, y, val, c_DimFg, c_BoardBg);
}

const vector<string>* Viewer::loadSource(const string& path)
{
  auto S = m_Sources.find(path);
  if (S != m_Sources.end()) return S->second.empty() ? NULL : &S->second;
  vector<string>& lines = m_Sources[path];
  ifstream f(path);
  string line;
  while (f && getline(f, line)) {
    // tabs expanded, end of lines removed
    string out;
    for (char ch : line) {
      if (ch == '\t') out.append(4 - (out.size() % 4), ' ');
      else if (ch != '\r') out += ch;
    }
    lines.push_back(out);
  }
  if (lines.empty() && f.eof()) lines.push_back(""); // empty file
  return lines.empty() ? NULL : &lines;
}

void Viewer::drawSource(TermScreen& scr, int y0, int y1, int line_var)
{
  const t_var&     v      = m_Trace.vars[line_var];
  const t_scope&   s      = m_Trace.scopes[v.scope];
  const t_changes& c      = m_Trace.changes[v.handle];
  int              i      = changeAt(c, m_Cursor);
  int              line   = (i >= 0 && c.narrow) ? (int)c.values[i] : 0;
  const vector<string>* src = loadSource(s.source);
  // separator
  string title = " " + fileName(s.source) + (line > 0 ? ":" + to_string(line) : "  (no source line)") + " ";
  scr.fill(0, scr.w, y0, 0x2500, c_RulerFg, -1);
  scr.put(1, y0, title, roleColor(e_Line), -1, A_Bold);
  if (src == NULL) {
    scr.put(2, y0 + 1, "cannot open " + s.source, c_ErrorFg, -1);
    return;
  }
  int h     = y1 - y0 - 1;
  int first = max(1, line - h / 2);
  first     = max(1, min(first, (int)src->size() - h + 1));
  for (int r = 0; r < h; ++r) {
    int n = first + r;
    if (n > (int)src->size()) break;
    int  y   = y0 + 1 + r;
    bool cur = n == line;
    char num[16];
    snprintf(num, sizeof(num), "%5d ", n);
    int16_t bg = cur ? c_LineBg : -1;
    if (cur) scr.fill(0, scr.w, y, ' ', -1, bg);
    scr.put(0, y, cur ? "▶" : " ", c_CursorFg, bg, A_Bold);
    int x = scr.put(1, y, num, cur ? 255 : c_DimFg, bg);
    x = scr.put(x, y, "│ ", c_RulerFg, bg);
    scr.put(x, y, (*src)[n - 1], cur ? 255 : 252, bg, cur ? A_Bold : 0);
  }
}

// -----------------------------------------------------------------------------

string Viewer::cursorTitle()
{
  int    cy  = cycleAt(m_Cursor);
  string run;
  if (m_RunLeft != 0) {
    run = " │ ▶ running, " + to_string(m_SimCycle) + " cycles"
        + (m_RunLeft > 0 ? " (" + to_string(m_RunLeft) + " to go)" : "")
        + ", " + megabytes(m_MemBytes) + "/" + megabytes(m_MemBudget);
  }
  return " " + fileName(m_Trace.path) + run
       + " │ t=" + to_string(m_Cursor) + (cy >= 0 ? " cycle " + to_string(m_Trace.cycle0 + cy) : "") + " ";
}

void Viewer::draw(TermScreen& scr)
{
  scr.clear();
  if (m_View >= 0) { drawPeriph(scr); return; }
  int W = scr.w, H = scr.h;
  // columns: names | values | waves, sized for all the signals so that they do not jump
  int name_w = 12, val_w = 6;
  for (const auto& sc : m_Trace.scopes) {
    name_w = max(name_w, 2 * max(0, sc.depth) + (int)sc.name.size() + 3);
  }
  for (int v = 0; v < (int)m_Trace.vars.size(); ++v) {
    const t_var& var = m_Trace.vars[v];
    if (var.role == e_File) continue;
    name_w = max(name_w, 2 * max(0, m_Trace.scopes[var.scope].depth) + (int)var.name.size() + 5);
    int digits = var.width == 0 ? 16
               : m_Radix[v] == e_Bin ? var.width
               : m_Radix[v] == e_Hex ? (var.width + 3) / 4
               : (int)ceil(min(var.width, 64) * 0.30103) + 1;
    val_w = max(val_w, digits + 2);
  }
  name_w = min(name_w, max(12, W / 3));
  val_w  = min(val_w, max(6, W / 5));
  int wave_x = name_w + 1 + val_w + 1;
  int wave_w = max(1, W - wave_x);
  if (wave_w != m_WaveW) {
    m_WaveW = wave_w;
    if (!m_ZoomInit) { defaultZoom(); m_ZoomInit = true; }
    scrollToCursor();
  }
  // rows: title, [LEDs], ruler, signals, [source], status
  int sel_var  = m_Rows.empty() ? -1 : m_Rows[m_Sel].var;
  int line_var = lineVar(sel_var);
  bool split   = line_var >= 0 && !m_Trace.scopes[m_Trace.vars[line_var].scope].source.empty() && H >= 16;
  int leds_y   = m_Leds >= 0 && H >= 8 ? 1 : -1;
  int ruler_y  = leds_y < 0 ? 1 : 2;
  int list_y   = ruler_y + 1;
  int list_end = H - 1;
  int src_y    = 0;
  if (split) {
    int src_h = max(5, H / 3);
    src_y     = H - 1 - src_h - 1;
    list_end  = src_y;
  }
  m_ListH = max(1, list_end - list_y);
  if (m_Sel < m_Top) m_Top = m_Sel;
  if (m_Sel >= m_Top + m_ListH) m_Top = m_Sel - m_ListH + 1;
  m_Top = max(0, min(m_Top, max(0, (int)m_Rows.size() - m_ListH)));
  // title
  {
    scr.fill(0, W, 0, ' ', c_TitleFg, c_TitleBg);
    char buf[256];
    double cycles = m_Trace.posedges.size() >= 2
      ? m_WaveW * m_Tpc * (double)(m_Trace.posedges.size() - 1) / (double)(m_Trace.posedges.back() - m_Trace.posedges.front())
      : m_WaveW * m_Tpc;
    snprintf(buf, sizeof(buf), "%s│ view %.4g %s ", cursorTitle().c_str(),
      cycles, m_Trace.posedges.size() >= 2 ? "cycles" : "time units");
    int x = scr.put(0, 0, buf, c_TitleFg, c_TitleBg, A_Bold);
    if (sel_var >= 0) {
      const t_var& v = m_Trace.vars[sel_var];
      const char *rad[] = {"hex", "int", "bin"};
      string info = "│ " + m_Trace.scopes[v.scope].path + "." + v.name
                  + (v.width > 1 ? " [" + to_string(v.width) + "] " + rad[m_Radix[sel_var]] : "")
                  + (v.usage.empty() ? "" : " " + v.usage);
      scr.put(x, 0, info, c_TitleFg, c_TitleBg);
    }
  }
  // LEDs, ruler
  if (leds_y >= 0) drawLeds(scr, leds_y);
  drawRuler(scr, wave_x, ruler_y);
  // signals
  int cursor_col = timeToCol(m_Cursor);
  for (int r = m_Top; r < (int)m_Rows.size() && list_y + r - m_Top < list_end; ++r) {
    int            y   = list_y + r - m_Top;
    const t_row&   row = m_Rows[r];
    const t_scope& s   = m_Trace.scopes[row.scope];
    bool           sel = r == m_Sel;
    int16_t        bg  = sel ? c_SelBg : -1;
    if (sel) scr.fill(0, W, y, ' ', -1, bg);
    int x = 2 * max(0, s.depth);
    if (row.var < 0) {
      x = scr.put(x, y, m_Expanded[row.scope] ? "▾ " : "▸ ", c_ScopeFg, bg, 0, name_w);
      x = scr.put(x, y, s.name, c_ScopeFg, bg, A_Bold, name_w);
      // module and source
      string info = s.module.empty() ? "" : s.module;
      if (!s.source.empty()) info += (info.empty() ? "" : "  ") + fileName(s.source);
      if (!info.empty()) scr.put(max(x + 2, name_w + 2), y, info, c_DimFg, bg, 0, W);
      continue;
    } else {
      const t_var&     v = m_Trace.vars[row.var];
      const t_changes& c = m_Trace.changes[v.handle];
      int16_t fg = roleColor(v.role);
      x = scr.put(x + 2, y, roleGlyph(v.role), fg, bg, 0, name_w);
      x = scr.put(x + 1, y, v.name, fg, bg, sel ? A_Bold : 0, name_w);
      if (x >= name_w && utf8Length(v.name) > 0) scr.putChar(name_w - 1, y, 0x2026 /*…*/, fg, bg);
      // value at cursor
      string val = formatValue(c, changeAt(c, m_Cursor), v.width, m_Radix[row.var]);
      if (utf8Length(val) > val_w - 1) val = val.substr(0, val_w - 2) + "…";
      if (v.width > 1) {
        const char rad[] = {'h', 'd', 'b'};
        scr.putChar(name_w + 1, y, rad[m_Radix[row.var]], c_DimFg, bg);
      }
      scr.put(name_w + 2, y, val, fg, bg, A_Bold, name_w + 1 + val_w);
      drawWave(scr, wave_x, y, row.var, fg, bg);
    }
    scr.putChar(name_w, y, 0x2502 /*│*/, c_RulerFg, bg);
    scr.putChar(name_w + 1 + val_w, y, 0x2502, c_RulerFg, bg);
    if (cursor_col >= 0 && cursor_col < m_WaveW) scr.setBg(wave_x + cursor_col, y, c_CursorBg);
  }
  // source
  if (split) drawSource(scr, src_y, H - 1, line_var);
  // status
  drawStatus(scr, "←→ change  ⇧←→/h l cycle  PgUp/Dn page  +- zoom  0 16 cycles  f fit  r/R radix  ⏎ fold");
}

void Viewer::drawStatus(TermScreen& scr, const string& help)
{
  int y = scr.h - 1;
  scr.fill(0, scr.w, y, ' ', c_StatusFg, c_StatusBg);
  if (m_EditRun) {
    scr.put(0, y, " cycles to run, then pause: " + m_EditText + "▏  (⏎ to confirm, " + to_string(m_RunLength) + " last)",
            c_StatusFg, c_StatusBg, A_Bold);
    return;
  }
  if (!m_Message.empty()) {
    scr.put(0, y, " " + m_Message, c_StatusFg, c_StatusBg, A_Bold);
    return;
  }
  int next = m_View + 1 < (int)m_Periphs.size() ? m_View + 1 : -1;
  string view = m_Periphs.empty() ? "" : "  v " + viewName(next);
  string run  = m_RunLength == 0 ? "" : m_RunLeft != 0 ? "  c pause" : "  c run  C run n";
  scr.put(0, y, " " + help + view + run + "  q quit", c_StatusFg, c_StatusBg);
}

// -----------------------------------------------------------------------------

string Viewer::viewName(int view)
{
  return view < 0 ? "waves" : m_Periphs[view]->name();
}

void Viewer::cycleView(int d)
{
  int n  = (int)m_Periphs.size() + 1; // the waves, then the peripherals
  m_View = (m_View + 1 + d + n) % n - 1;
  if (m_View >= 0 && !m_Decoded[m_View]) {
    m_Periphs[m_View]->decode();
    m_Decoded[m_View] = true;
  }
}

void Viewer::drawPeriph(TermScreen& scr)
{
  Peripheral& p = *m_Periphs[m_View];
  int W = scr.w, H = scr.h;
  // title
  scr.fill(0, W, 0, ' ', c_TitleFg, c_TitleBg);
  int x = scr.put(0, 0, cursorTitle(), c_TitleFg, c_TitleBg, A_Bold);
  scr.put(x, 0, "│ " + p.info(*this), c_TitleFg, c_TitleBg);
  // status
  if (p.modal()) {
    scr.fill(0, W, H - 1, ' ', c_StatusFg, c_StatusBg);
    scr.put(0, H - 1, " " + p.help(), c_StatusFg, c_StatusBg);
  } else {
    drawStatus(scr, p.help());
  }
  // view
  p.draw(scr, 1, H - 1, *this);
}

// LLM assisted <end>
