// @sylefeb, trace of silixel_silice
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
#include <iterator>
#include <algorithm>
#include <cstdint>
using namespace std;

#include "../session.h"

// LLM assisted <start>

// role of a variable
typedef enum {
  e_Var,     // Silice variable (or any signal of a generic trace)
  e_Input,
  e_Output,
  e_Clock,
  e_Reset,
  e_State,   // FSM state register
  e_Line,    // FSM source line
  e_File     // source file of the unit
} e_role;

// value changes of a trace signal (one per handle, shared by aliases)
typedef struct {
  vector<uint64_t> times;
  vector<uint64_t> values;  // narrow signals: value bits
  vector<uint8_t>  xz;      // narrow signals: 1 if the value has x/z bits
  vector<string>   strs;    // wide (> 64 bits), string and real signals: values as text
  bool             narrow = true;
} t_changes;

// variable of the trace
typedef struct {
  string name;
  int    scope   = -1;
  int    handle  = 0;   // index in t_trace::changes
  int    width   = 1;   // 0 for strings
  int    fst_type = 0;
  e_role role    = e_Var;
  string usage;         // Silice usage (ff, wire, ...)
  int    fsm     = -1;  // FSM index for e_State and e_Line
} t_var;

// scope of the trace (a Silice unit instance in Silice traces)
typedef struct {
  string      path;     // dot separated
  string      name;
  int         parent = -1;
  int         depth  = 0;
  vector<int> vars;     // in display order
  vector<int> children;
  bool        unit   = false; // described in the Silice sidecar
  string      module;
  string      source;   // source file path, empty if unknown
} t_scope;

typedef struct {
  string            path;
  vector<t_scope>   scopes;   // 0 is an unnamed root
  vector<t_var>     vars;
  vector<t_changes> changes;  // indexed by handle
  uint64_t          t_start = 0;
  uint64_t          t_end   = 0;
  int               clock   = -1; // design clock (var index)
  int               top     = -1; // top module scope: the Silice main unit, or the shallowest scope with ports
  vector<uint64_t>  posedges;     // posedges of the design clock
  int64_t           cycle0  = 0;  // cycle of posedges[0] (posedges forgotten before it)
  string            blif;         // blif path (from the sidecar)
} t_trace;

// fills a trace with the declarations and value changes of a simulation
class LiveTracer : public Tracer
{
public:
  // path is displayed as the name of the trace
  LiveTracer(t_trace& trace, const string& path);
  void          setScope(string name) override;
  void          unSetScope(string name) override;
  // (type: fstVarType)
  TracerHandle *addSignal(string label, int type, int width) override;
  void          setTime(uint64_t t) override;
  // value as a string of bits, MSB first
  void          setValue(TracerHandle *handle, string value) override;
  // variable length value (strings)
  void          setValue(TracerHandle *handle, const char *v, int len) override;
private:
  class LiveHandle : public TracerHandle
  {
  public:
    LiveHandle(int index_) : index(index_) { }
    int index; // in t_trace::changes
  };
  t_trace&         m_Trace;
  vector<unique_ptr<LiveHandle> > m_Handles;
  map<string, int> m_ScopeIds;
  vector<int>      m_Stack;
  uint64_t         m_Time = 0;
};

// applies roles, sorts the variables and finds the design clock (after the sidecar is applied)
void finalizeTrace(t_trace& _trace);
// appends the posedges of the design clock from time t_from (after values are appended)
void extendTrace(t_trace& _trace, uint64_t t_from);
// memory allocated for the values of the trace, in bytes (strings counted without their text)
uint64_t traceBytes(const t_trace& trace);
// time from which the most recent half of the trace is kept, a posedge of the design clock if any
uint64_t halfTime(const t_trace& trace);
// forgets the changes before t, the trace then starts at t with the values at t
void     forgetTrace(t_trace& _trace, uint64_t t);

// keeps the elements [i, end) of _v, reallocated to their size
template <typename T> void keepFrom(vector<T>& _v, size_t i)
{
  i = min(i, _v.size());
  vector<T>(make_move_iterator(_v.begin() + i), make_move_iterator(_v.end())).swap(_v);
}

// index of the last change at or before t, -1 if none
int  changeAt(const t_changes& c, uint64_t t);
// first change index with time >= t
int  changeFrom(const t_changes& c, uint64_t t);
// time of the next change after t (returns false if none)
bool nextChange(const t_changes& c, uint64_t t, uint64_t& _next);
// time of the previous change before t (returns false if none)
bool prevChange(const t_changes& c, uint64_t t, uint64_t& _prev);

// radix of a displayed value
typedef enum { e_Hex = 0, e_Dec = 1, e_Bin = 2 } e_radix;
// formats change i of c, empty if i < 0
string formatValue(const t_changes& c, int i, int width, e_radix radix);

// LLM assisted <end>
