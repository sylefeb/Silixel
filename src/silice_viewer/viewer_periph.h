// @sylefeb, peripherals of silixel_silice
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
#include <memory>
#include <cstdint>
using namespace std;

#include "viewer_trace.h"
#include "viewer_term.h"

// LLM assisted <start>

// services of the viewer used by the peripheral views
class PeriphHost
{
public:
  virtual ~PeriphHost() {}
  virtual uint64_t cursor() const = 0;
  virtual void     moveCursor(uint64_t t) = 0;
};

// peripheral connected to the design, with its own view of the trace
class Peripheral
{
public:
  virtual ~Peripheral() {}
  // short name, e.g. VGA
  virtual string name() const = 0;
  // decodes the trace, called once before the first view
  virtual void   decode() = 0;
  // updates the view while the simulation runs (decodes again by default)
  virtual void   refresh() { decode(); }
  // the trace is about to forget its changes before t
  virtual void   forget(uint64_t t) {}
  // title bar information
  virtual string info(PeriphHost& host) = 0;
  // keys help of the status bar
  virtual string help() const = 0;
  // draws the view in the screen rows [y0,y1)
  virtual void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) = 0;
  // handles a key, returns false if not handled
  virtual bool   key(int k, PeriphHost& host) = 0;
  // true while the view takes all the keys (e.g. a menu)
  virtual bool   modal() const { return false; }
};

// options of the peripherals, from the command line
typedef struct {
  string oled;    // OLED variant, e.g. st7789:240x240 (empty: detected)
  string flash;   // initial content of the SPI flash, file[@offset] (empty: zeros)
  string psram;   // initial content of the QSPI PSRAM, file[@offset] (empty: zeros)
  string sdram;   // initial content of the SDRAM, file[@offset] (empty: zeros)
  string sdcard;  // image of the SD card (empty: blank card)
  double uart_period = 0; // UART bit period in cycles (0: detected)
} t_periph_options;

// peripheral kind: adds a peripheral for each match in the trace
typedef struct {
  const char *kind;
  void      (*detect)(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found);
} t_periph_kind;

// detects the peripherals of the trace, in the order of the registered kinds
void detectPeripherals(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found);

// registered kinds
void detectVGA(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found);
void detectHDMI(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found);
void detectOLED(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found);

// port of the top module with one of the names (in order of preference), -1 if none
// (any shallowest variable if the top module is unknown)
int  findTopPort(const t_trace& trace, const vector<string>& names, int width = -1);
// shallowest variable with one of the names, -1 if none
int  findVar(const t_trace& trace, const vector<string>& names, int width = -1);
// port of the top module, or else shallowest variable
int  findSignal(const t_trace& trace, const vector<string>& names, int width = -1);

// -----------------------------------------------------------------------------

class Session;

// ports of the simulated design, for the devices
class SimPorts
{
public:
  SimPorts(Session& session) : m_Session(session) {}
  // port with one of the names (in order of preference): the signal name, or the
  // bits name[0], name[1], ...; of the given width if > 0, -1 if none
  int      find(const vector<string>& names, int width = -1);
  // port made of single bit ports, LSB first (-1 if one is -1)
  int      concat(const vector<int>& bits);
  int      width(int port) const { return (int)m_Ports[port].size(); }
  uint64_t get(int port) const;
  // sets an input port (only the changed bits)
  void     set(int port, uint64_t v);
  // current cycle, and trace time of a call of SimDevice::cycle
  int      cycle() const;
  uint64_t time(bool clock_high) const { return ((uint64_t)cycle() << 1) + (clock_high ? 1 : 0); }
private:
  Session&         m_Session;
  vector<vector<int> >  m_Ports; // signal indices, LSB first
};

// device connected to the design during the simulation: reads its outputs and
// sets its inputs (an input bit changes at most once per main cycle)
class SimDevice
{
public:
  virtual ~SimDevice() {}
  virtual string name() const = 0;
  // binds to the design ports, false if absent
  virtual bool   bind(SimPorts& io) = 0;
  // after the settle of each half cycle: reads outputs, sets inputs
  virtual void   cycle(SimPorts& io, bool clock_high) = 0;
  // view of the device (refers to the device), NULL if none
  virtual Peripheral *view() { return NULL; }
  // memory allocated for the recorded history (e.g. a log of the accesses), in bytes
  virtual uint64_t historyBytes() const { return 0; }
  // forgets the history before trace time t
  virtual void     forget(uint64_t /*t*/) {}
};

// device kind: creates its devices, kept if bound
typedef struct {
  const char *kind;
  void      (*create)(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
} t_simdev_kind;

// creates the devices of the registered kinds
void createSimDevices(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);

// registered kinds
void createFlash(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
void createPsram(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
void createUart(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
void createSdcard(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
#ifdef SILIXEL_SDRAM
void createSdram(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created);
#endif

// splits the initial content of a memory, file[@offset] (offset in decimal or
// 0x hexadecimal), false on an invalid offset
bool parseLoadSpec(const string& spec, string& _path, size_t& _offset, string& _err);

// -----------------------------------------------------------------------------

// reads the values of a narrow signal at increasing times
class Sampler
{
public:
  Sampler(const t_changes *c, uint64_t dflt = 0) : m_C(c), m_Default(dflt) {}
  // value at t (dflt before the first change, without signal, or on x/z)
  uint64_t at(uint64_t t)
  {
    if (m_C == NULL) return m_Default;
    while (m_I + 1 < (int)m_C->times.size() && m_C->times[m_I + 1] <= t) ++m_I;
    return (m_I >= 0 && m_C->times[m_I] <= t && !m_C->xz[m_I]) ? m_C->values[m_I] : m_Default;
  }
  // starts at t: the next calls of at take times after t
  void seek(uint64_t t) { if (m_C != NULL) m_I = changeAt(*m_C, t); }
private:
  const t_changes *m_C;
  uint64_t         m_Default;
  int              m_I = -1;
};

// LLM assisted <end>
