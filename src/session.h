// @sylefeb, simulation session shared by silixel_trace and silixel_silice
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

// -----------------------------------------------------------------------------
#pragma once
// -----------------------------------------------------------------------------

#include <vector>
#include <string>
#include <map>
#include <functional>
using namespace std;

#include "simul_cpu.h"

#include "fstapi/fstapi.h"

// traced signal
typedef struct {
  string     name;
  string     base_name;
  string     scope;     // hierarchical scope (dot separated)
  string     group_id;  // key to group the bits of a variable
  string     label;     // display name
  int        bit_index;
  int        lut_index;
  fstHandle  fst_handle;
  fstVarType fst_type;
} t_watch;

// traced signal grouped by watched bits for efficiency
typedef struct {
  const t_watch         *first; // first watch of the group (FST handle, names)
  vector<pair<int,int> > bits;  // pair <watched signal index, position in value>
  string                *value; // current value (in the map of values)
  string                 prev;  // last traced value
} t_watch_group;

// -----------------------------------------------------------------------------

// Implements a Silixel session simulating a design on the CPU
// This is regrouped in a class to facilitate later extending it
class Session
{
private:

  void   callback(bool clock_high);
  void   prepareDirty();
  void   markDirty();
  void   traceGroup(t_watch_group& g, bool force);

protected:

  // selects the watches, by default all signals of the netlist
  virtual void selectWatches();
  // adds more variables to the trace
  virtual void traceSetup() {}
  // traces the values of these variables, at the end of each cycle
  virtual void traceStep()  {}

  string                    m_Blif;
  bool                      m_HasReset = false;
  // design
  vector<uint>              m_ExtClocks; // external clocks driving the design (typicall just one)
  vector<t_lut>             m_Luts;
  vector<t_bram>            m_Brams;
  vector<pair<string,int> > m_Outbits;
  vector<int>               m_Ones;
  map<string, int>          m_Indices;
  vector<int>               m_StepStarts;
  vector<int>               m_StepEnds;
  vector<uchar>             m_Depths;
  vector<int>               m_Fanout;
  // simulation state
  vector<uchar>             m_Outputs;
  vector<int>               m_ComputeLists;
  int                       m_Cycle      = 0;
  bool                      m_Propagate  = false;
  function<void(bool)>      m_Callback;
  // traced signals
  fstWriterContext         *m_Fst = NULL;
  vector<t_watch>           m_Watches;
  map<string, int>          m_BitCounts;
  map<string, string>       m_Values;
  vector<t_watch_group>     m_WatchGroups;
  bool                      m_SimulNegEdge = false; // whether negedge has to be simulated
  fstHandle                 m_FstClock = 0;
  // change detection of the traced groups
  vector<int>               m_LutWatchGroupStart; // start of a LUT group in m_LutWatchGroupList
  vector<int>               m_LutWatchGroupList;  // all the LUT groups one after the other
  vector<uint64_t>          m_OutputsSnapshot;    // record of all D/Q outputs for change detection
  vector<uchar>             m_DirtyWatchGroups;   // indicates which groups changed

public:

  Session() {}
  virtual ~Session() {}

  Session(const Session&)            = delete;
  Session& operator=(const Session&) = delete;

  // load the design
  void   load(string blif_path);
  // add variable traces (FST)
  void   trace(fstWriterContext *fst);
  // simulate one cycle
  void   step();
  // callback(clock_high), called after half cycles
  // (the place where to call externally simulated peripherals)
  void   setCallback(function<void(bool)> cb) { m_Callback = cb; }
  // value of a signal (index as returned by signalToIndex())
  bool   getSignal(int sig) const { return (m_Outputs[sig >> 1] >> (sig & 1)) & 1; }
  // sets an input signal (propagates after the callback)
  void   setSignal(int sig, bool v);

  int                          cycle()          const { return m_Cycle; }
  const map<string, int>&      signalToIndex()  const { return m_Indices; }
  const vector<t_watch_group>& watchGroups()    const { return m_WatchGroups; }

};

// -----------------------------------------------------------------------------
