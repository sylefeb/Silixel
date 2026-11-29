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

#pragma once

#include <vector>
#include <string>
#include <map>
#include <memory>
using namespace std;

#include "viewer_trace.h"
#include "viewer_term.h"
#include "viewer_periph.h"

// LLM assisted <start>

class Viewer : public PeriphHost
{
public:
  Viewer(t_trace& trace, const t_periph_options& opts = t_periph_options());
  void draw(TermScreen& scr);
  // handles a key, returns false to quit
  bool key(int k);
  // PeriphHost
  uint64_t cursor() const override { return m_Cursor; }
  void     moveCursor(uint64_t t) override;

  // simulation control (c pauses/resumes, C runs n cycles), starts running
  // unless paused; mem_budget is the memory of the history, displayed while running
  void     startRun(int n, int cycle, uint64_t mem_budget, bool paused);
  // cycles to simulate before pausing: 0 when paused, < 0 without limit
  int64_t  runLeft() const { return m_RunLeft; }
  // n cycles were simulated, cycle is the total, mem_bytes the memory of the history
  void     ran(int n, int cycle, uint64_t mem_bytes);
  // the trace is about to forget its changes before t
  void     forget(uint64_t t);
  // the start of the trace moved forward (the history before it is forgotten)
  void     forgot();
  void     setMessage(const string& msg)  { m_Message = msg; }
  // adds a view (e.g. of a simulated device)
  void     addPeripheral(unique_ptr<Peripheral> p);
  // values were appended to the trace, final at the end of a run
  // (the peripheral views are decoded again)
  void     traceExtended(bool final);

private:
  // displayed row: a scope header (var < 0) or a variable
  typedef struct { int scope; int var; } t_row;

  t_trace&                  m_Trace;
  vector<t_row>             m_Rows;
  vector<bool>              m_Expanded;  // per scope
  vector<e_radix>           m_Radix;     // per var
  map<string, vector<string> > m_Sources; // loaded source files
  int      m_Sel      = 0;
  int      m_Top      = 0;
  uint64_t m_Cursor   = 0;
  double   m_TLeft    = 0;   // time at the left of the waves
  double   m_Tpc      = 1;   // time per column
  int      m_WaveW    = 0;   // width of the waves, from the last draw
  int      m_ListH    = 1;   // height of the signal list, from the last draw
  bool     m_ZoomInit = false;
  // peripheral views
  vector<unique_ptr<Peripheral> > m_Periphs;
  vector<bool> m_Decoded;      // per peripheral
  int      m_View     = -1;    // displayed peripheral, -1 for the waves
  int      m_Leds     = -1;    // board LEDs (var index), -1 if none
  string   m_Message;          // status bar message, until the next key
  // simulation runs
  uint64_t m_TEndSeen   = 0;   // end of the trace at the last extension
  int      m_RunLength  = 0;   // cycles run by C, 0 if there is no simulation
  int64_t  m_RunLeft    = 0;
  int      m_SimCycle   = 0;
  uint64_t m_MemBudget  = 0;   // memory budget of the history
  uint64_t m_MemBytes   = 0;   // memory of the history, at the last run
  double   m_DecodeAt   = 0;   // time of the last decode of the view while running (s)
  double   m_DecodeDur  = 0;   // and its duration
  bool     m_EditRun    = false; // editing the run length
  string   m_EditText;

  void     buildRows();
  void     buildScopeRows(int scope);
  void     defaultZoom();
  void     fitZoom();
  void     zoom(double factor);
  void     scrollToCursor();
  bool     nextEvent(bool forward, uint64_t& _t);
  int      lineVar(int var);   // var if it is a line var, -1 otherwise
  int      cycleAt(uint64_t t);
  int      timeToCol(uint64_t t);
  void     drawWave(TermScreen& scr, int x0, int y, int var, int16_t fg, int16_t bg);
  void     drawRuler(TermScreen& scr, int x0, int y);
  void     drawLeds(TermScreen& scr, int y);
  void     drawSource(TermScreen& scr, int y0, int y1, int line_var);
  const vector<string>* loadSource(const string& path);
  string   cursorTitle();
  void     cycleView(int d);   // next (d=1) or previous (d=-1) view
  string   viewName(int view);
  void     drawPeriph(TermScreen& scr);
  void     drawStatus(TermScreen& scr, const string& help);
  void     editRunKey(int k);
  void     resumeRun(int64_t n);
  void     pauseRun();
};

// LLM assisted <end>
