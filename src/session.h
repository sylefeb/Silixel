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

#include "simul_cpu.h"

#include "fstapi/fstapi.h"

// -----------------------------------------------------------------------------

class Tracer
{
public:
  Tracer() { }
  virtual ~Tracer() { }

  class TracerHandle { public: virtual ~TracerHandle() {} };

  virtual void setScope(std::string scope) = 0;
  virtual void unSetScope(std::string scope) = 0;
  virtual void setValue(TracerHandle *handle, std::string value) = 0;
  virtual void setValue(TracerHandle *handle, const char *v, int len) = 0;
  virtual TracerHandle *addSignal(std::string label, int type, int width) = 0;
  virtual void setTime(uint64_t t) = 0;

};

class FstTracer : public Tracer
{
private:

  fstWriterContext *m_Fst = NULL;

public:

  FstTracer() { }
  FstTracer(std::string fname);

  virtual ~FstTracer();

  void setScope(std::string scope) override
  {
    fstWriterSetScope(m_Fst, FST_ST_VCD_MODULE, scope.c_str(), NULL);
  }

  void unSetScope(std::string scope) override
  {
    fstWriterSetUpscope(m_Fst);
  }

  void setValue(TracerHandle *handle, std::string value) override;
  void setValue(TracerHandle *handle, const char *v, int len) override;

  TracerHandle *addSignal(std::string label, int type, int width) override
  {
    fstHandle h = fstWriterCreateVar(m_Fst, (fstVarType)type, FST_VD_IMPLICIT, width, label.c_str(), 0);
    return new FstTracerHandle(h, (fstVarType)type);
  }

  void setTime(uint64_t t) override
  {
    fstWriterEmitTimeChange(m_Fst, t);
  }

  class FstTracerHandle : public TracerHandle
  {
  public:
    FstTracerHandle() : fst_handle(0), fst_type(FST_VT_MIN) { }
    FstTracerHandle(fstHandle fst_handle_, fstVarType fst_type_)
    {
      fst_handle = fst_handle_;
      fst_type = fst_type_;
    }
    fstHandle  fst_handle;
    fstVarType fst_type;
  } t_traced_signal;

};

// -----------------------------------------------------------------------------

// traced signal
typedef struct {
  std::string           name;
  std::string           base_name;
  std::string           scope;     // hierarchical scope (dot separated)
  std::string           group_id;  // key to group the bits of a signal
  std::string           label;     // display name
  int                   bit_index;
  int                   lut_index;
  std::shared_ptr<Tracer::TracerHandle> handle;
} t_watch;

// traced signal grouped by watched bits for efficiency
typedef struct {
  const t_watch                    *first; // first watch of the group (FST handle, names)
  std::vector<std::pair<int, int> > bits;  // pair <watched signal index, position in value>
  std::string                      *value; // current value (in the map of values)
  std::string                       prev;  // last traced value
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
  // adds more signals to the trace
  virtual void traceSetup() {}
  // traces the values of these signals, at the end of each cycle
  virtual void traceStep()  {}

  // tracer
  Tracer *m_Tracer = nullptr;
  // design
  std::string                              m_Blif;
  bool                                     m_HasReset = false;
  std::vector<uint32_t>                    m_ExtClocks; // external clocks driving the design (typicall just one)
  std::vector<t_lut>                       m_Luts;
  std::vector<t_bram>                      m_Brams;
  std::vector<std::pair<std::string,int> > m_Outbits;
  std::vector<int>                         m_Ones;
  std::map<std::string, int>               m_Indices;
  std::vector<int>                         m_StepStarts;
  std::vector<int>                         m_StepEnds;
  std::vector<uchar>                       m_Depths;
  std::vector<int>                         m_Fanout;
  // simulation state
  std::vector<uchar>                       m_Outputs;
  std::vector<int>                         m_ComputeLists;
  int                                      m_Cycle      = 0;
  bool                                     m_Propagate  = false;
  std::function<void(bool)>                m_Callback;
  // traced signals
  std::vector<t_watch>                     m_Watches;
  std::map<std::string, int>               m_BitCounts;
  std::map<std::string, std::string>       m_Values;
  std::vector<t_watch_group>               m_WatchGroups;
  bool                                     m_SimulNegEdge = false; // whether negedge has to be simulated
  std::shared_ptr<Tracer::TracerHandle>    m_SigClock;
  // change detection of the traced groups
  std::vector<int>                         m_LutWatchGroupStart; // start of a LUT group in m_LutWatchGroupList
  std::vector<int>                         m_LutWatchGroupList;  // all the LUT groups one after the other
  std::vector<uint64_t>                    m_OutputsSnapshot;    // record of all D/Q outputs for change detection
  std::vector<uchar>                       m_DirtyWatchGroups;   // indicates which groups changed

  // helpers
  static string   base_name(string str);
  static string   scope_name(string str);
  static int      index(string str);
  static t_watch& add_watch(string signal, const map<string, int> &indices, vector<t_watch> &_watches);

public:

  Session(Tracer *tracer)
  {
    m_Tracer = tracer;
  }

  virtual ~Session() {}

  Session(const Session&)            = delete;
  Session& operator=(const Session&) = delete;

  // load the design
  void   load(std::string blif_path);
  // start tracing signals
  void   trace();
  // simulate one cycle
  void   step();
  // callback(clock_high), called after half cycles
  // (the place where to call externally simulated peripherals)
  void   setCallback(function<void(bool)> cb) { m_Callback = cb; }
  // value of a signal (index as returned by signalToIndex())
  bool   getSignal(int sig) const { return (m_Outputs[sig >> 1] >> (sig & 1)) & 1; }
  // sets an input signal (propagates after the callback)
  void   setSignal(int sig, bool v);

  int                               cycle()          const { return m_Cycle; }
  const std::map<std::string, int>& signalToIndex()  const { return m_Indices; }
  const std::vector<t_watch_group>& watchGroups()    const { return m_WatchGroups; }

};

// -----------------------------------------------------------------------------
