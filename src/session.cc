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
// --------------------------------------------------------------

#include <LibSL.h>

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <string>

using namespace std;

#include "session.h"
#include "blif.h"

// -----------------------------------------------------------------------------
// FST tracer implementation

FstTracer::FstTracer(std::string fname)
{
  m_Fst = fstWriterCreate(fname.c_str(), 1);
  if (m_Fst == NULL) {
    fprintf(stderr, "cannot open %s for writing\n",fname.c_str());
    exit(1);
  }
  fstWriterSetTimescale(m_Fst, 1);
}

FstTracer::~FstTracer()
{
  fstWriterClose(m_Fst);
}

void FstTracer::setValue(TracerHandle *handle, std::string value)
{
  auto h = dynamic_cast<FstTracerHandle *>(handle);
  sl_assert(h != nullptr);
  fstWriterEmitValueChange(m_Fst, h->fst_handle, value.c_str());
}

void FstTracer::setValue(TracerHandle *handle, const char *v, int len)
{
  auto h = dynamic_cast<FstTracerHandle *>(handle);
  sl_assert(h != nullptr);
  fstWriterEmitVariableLengthValueChange(m_Fst, h->fst_handle, v, len);
}

// -----------------------------------------------------------------------------
// Helpers

string Session::base_name(string str)
{
  size_t dpos = str.rfind('.');
  size_t pos = str.find('[');
  if (pos != std::string::npos) {
    if (dpos != std::string::npos) {
      return str.substr(dpos + 1, pos - dpos - 1);
    } else {
      return str.substr(0, pos);
    }
  } else if (dpos != std::string::npos) {
    return str.substr(dpos+1);
  } else {
    return str;
  }
}

string Session::scope_name(string str)
{
  size_t pos = str.find('[');
  size_t dpos = str.substr(0, pos).rfind('.');
  if (dpos != std::string::npos) {
    return str.substr(0, dpos);
  } else {
    return "";
  }
}

int Session::index(string str)
{
  size_t s = str.find('[');
  size_t e = str.find(']', s);
  if (s == std::string::npos || e == std::string::npos || s >= e - 1) {
    return -1; // no index
  }
  return std::stoi(str.substr(s + 1, e - s - 1));
}

t_watch& Session::add_watch(string signal, const map<string, int>& indices, vector<t_watch> &_watches)
{
  auto I = indices.find(signal);
  if (I == indices.end()) {
    fprintf(stderr, "<error> cannot find signal '%s' to watch\n", signal.c_str());
    exit(1);
  }
  t_watch w;
  w.name = signal;
  w.base_name = base_name(w.name);
  w.scope = scope_name(w.name);
  w.label = w.base_name;
  w.group_id = w.scope.empty() ? w.label : w.scope + "." + w.label;
  w.bit_index = index(w.name);
  w.lut_index = I->second;
  w.handle = std::make_shared<FstTracer::FstTracerHandle>(0, FST_VT_VCD_WIRE);
  _watches.push_back(w);
  return _watches.back();
}

// -----------------------------------------------------------------------------
// FST Helpers

map<string, string> g_FstRoots; // top-level scope => name in the FST trace

void renameFstRoot(string node, string name)
{
  g_FstRoots[node] = name;
}

string fstScope(string scope)
{
  string first = scope.substr(0, scope.find('.'));
  auto   R     = g_FstRoots.find(first);
  return R == g_FstRoots.end() ? scope : R->second + scope.substr(first.size());
}

void setScope(Tracer *tr,string scope)
{
  if (scope.empty()) {
    return;
  }
  vector<string> path;
  split(fstScope(scope), '.', path);
  for (auto node : path) {
    tr->setScope(node);
  }
}

void unsetScope(Tracer *tr,string scope)
{
  if (scope.empty()) {
    return;
  }
  vector<string> path;
  split(scope, '.', path);
  for (auto node : path) {
    tr->unSetScope(node);
  }
}

// -----------------------------------------------------------------------------

void Session::load(string blif_path)
{
  m_Blif = blif_path;

  /// load up design
  readDesign(blif_path.c_str(), m_Luts, m_Brams, m_Outbits, m_Ones, m_Indices);
  analyze(m_Luts, m_Brams, m_Outbits, m_Indices, m_Ones, m_StepStarts, m_StepEnds, m_Depths);
  buildFanout(m_Luts, m_Fanout);

  /// gather external clocks
  ForArray(m_Luts,l) {
    if (m_Luts[l].external && m_Luts[l].is_clock) {
      m_ExtClocks.push_back(l);
    }
  }

  /// add reset to init to ones
  m_HasReset = m_Indices.count("reset") > 0;
  if (m_HasReset) {
    m_Ones.push_back(m_Indices.at("reset"));
  }

  /// simulate
  simulInit_cpu(m_Luts, m_Brams, m_StepStarts, m_StepEnds, m_Ones, m_ComputeLists, m_Outputs);

  /// select the signals to watch
  selectWatches();
  if (m_HasReset) {
    add_watch("reset", m_Indices, m_Watches);
  }
  // group individual bits being watched
  for (auto &w : m_Watches) {
    m_BitCounts[w.group_id] = max(m_BitCounts[w.group_id], w.bit_index+1);
  }
  // group watched values for efficiency during updates at each cycle
  // (m_Watches and m_Values no longer change, the groups point into them)
  map<string, int> group_idxs;
  for (const auto& w : m_Watches) {
    if (group_idxs.count(w.group_id) == 0) { // new watch group
      group_idxs[w.group_id] = (int)m_WatchGroups.size(); // index of new group
      int width = max(1, m_BitCounts[w.group_id]);   // bit-width (already in bitcounts)
      m_Values[w.group_id].assign(width, '0'); // set value to null
      t_watch_group g; // watch group to insert
      g.first = &w;    // direct access to first in group (pointer in std::vector)
      g.value = &m_Values.at(w.group_id); // value (pointer to string in std::map)
      m_WatchGroups.push_back(g);
    }
    // find group and the watched bit to it
    t_watch_group& g = m_WatchGroups[group_idxs.at(w.group_id)];
    int pos = w.bit_index > -1 ? (int)g.value->size() - 1 - w.bit_index : 0;
    g.bits.push_back(make_pair(w.lut_index, pos));
  }
  // the low half of a cycle is simulated if some logic reads the main clock
  m_SimulNegEdge = false;
  for (int s : m_ExtClocks) {
    m_SimulNegEdge = m_SimulNegEdge || m_Fanout[m_Fanout[s]] != -1;
  }
  // propagate the combinational logic
  simulCycle_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
  // prepare the dirty bits
  prepareDirty();
}

// -----------------------------------------------------------------------------

// automatically add all signals as watches
void Session::selectWatches()
{
  for (auto signal : m_Indices) {
    // external clocks are traced as 'clock'
    const t_lut& lut = m_Luts[signal.second >> 1];
    if (signal.first[0] != '$' && !(lut.external && lut.is_clock)) {
      auto &w = add_watch(signal.first, m_Indices, m_Watches);
      auto h = dynamic_cast<FstTracer::FstTracerHandle *>(w.handle.get());
      if (h != nullptr) {
        h->fst_type = FST_VT_VCD_WIRE;
      }
    }
  }
}

// -----------------------------------------------------------------------------

// D/Q bits of 8 LUTs (the other bits tag states during computations)
static const uint64_t c_DQMask = 0x0303030303030303ull;

static inline uint64_t outputsWord(const vector<uchar>& outputs, size_t w)
{
  uint64_t v = 0;
  size_t   i = w << 3;
  memcpy(&v, outputs.data() + i, min<size_t>(8, outputs.size() - i));
  return v & c_DQMask;
}

// -----------------------------------------------------------------------------

void Session::prepareDirty()
{
  // watch groups of the watched LUTs
  vector<vector<int> > lut_groups(m_Outputs.size());
  for (int g = 0; g < (int)m_WatchGroups.size(); ++g) {
    for (const auto& b : m_WatchGroups[g].bits) {
      vector<int>& gs = lut_groups[b.first >> 1]; // where to add
      if (gs.empty() || gs.back() != g) { // add if first or different from last
        gs.push_back(g);
      }
    }
  }
  // build the common group list and start indices
  m_LutWatchGroupStart.assign(m_Outputs.size() + 1, 0);
  m_LutWatchGroupList.clear();
  for (int l = 0; l < (int)m_Outputs.size(); ++l) {
    m_LutWatchGroupStart[l] = (int)m_LutWatchGroupList.size(); // record start
    // concatenate in group list
    m_LutWatchGroupList.insert(m_LutWatchGroupList.end(), lut_groups[l].begin(), lut_groups[l].end());
  }
  m_LutWatchGroupStart[m_Outputs.size()] = (int)m_LutWatchGroupList.size();
  // record the first snapshot
  m_OutputsSnapshot.resize((m_Outputs.size() + 7) >> 3);
  for (size_t w = 0; w < m_OutputsSnapshot.size(); ++w) {
    m_OutputsSnapshot[w] = outputsWord(m_Outputs, w);
  }
  // everyone starts dirty (!)
  m_DirtyWatchGroups.assign(m_WatchGroups.size(), 1);
}

// -----------------------------------------------------------------------------

// mark all groups reading LUTs that changed
void Session::markDirty()
{
  for (size_t w = 0; w < m_OutputsSnapshot.size(); ++w) {
    uint64_t v = outputsWord(m_Outputs, w);
    if (v == m_OutputsSnapshot[w]) { // change?
      continue; // none
    }
    uint64_t diff = v ^ m_OutputsSnapshot[w];
    m_OutputsSnapshot[w] = v;
    // (byte k is LUT 8w+k, little endian)
    for (int k = 0; k < 8; ++k) {
      if (((diff >> (k << 3)) & 0xff) == 0) { // change in byte?
        continue; // none
      }
      int l = (int)(w << 3) + k;
      for (int i = m_LutWatchGroupStart[l]; i < m_LutWatchGroupStart[l + 1]; ++i) {
        m_DirtyWatchGroups[m_LutWatchGroupList[i]] = 1;
      }
    }
  }
}

// -----------------------------------------------------------------------------

// gathers the bits of a dirty group, traced if changed (or if force)
void Session::traceGroup(t_watch_group& g, bool force)
{
  string& v = *g.value;
  for (const auto& b : g.bits) {
    v[b.second] = ((m_Outputs[b.first >> 1] >> (b.first & 1)) & 1) ? '1' : '0';
  }
  if (force || v != g.prev) {
    m_Tracer->setValue(g.first->handle.get(), v);
    g.prev = v;
  }
}

// -----------------------------------------------------------------------------

void Session::trace()
{
  m_Tracer->setScope("top");
  // one variable per group of bits
  set<string> added;
  for (auto& w : m_Watches) {
    if (!added.count(w.group_id)) {
      added.insert(w.group_id);
      setScope(m_Tracer,w.scope);
      w.handle = shared_ptr<Tracer::TracerHandle>(m_Tracer->addSignal(w.label, FST_VT_VCD_REG, max(1, m_BitCounts[w.group_id])));
      unsetScope(m_Tracer,w.scope);
    }
  }
  m_SigClock = shared_ptr<Tracer::TracerHandle>(m_Tracer->addSignal("clock", FST_VT_VCD_REG, 1));
  traceSetup();
}

// -----------------------------------------------------------------------------

void Session::setSignal(int sig, bool v)
{
  simulSetSignal_cpu(sig, v, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
  m_Propagate = true;
}

// -----------------------------------------------------------------------------

void Session::callback(bool clock_high)
{
  if (!m_Callback) {
    return;
  }
  m_Propagate = false;
  m_Callback(clock_high);
  if (m_Propagate) {
    // converge the logic
    simulCycle_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
    m_Propagate = false;
  }
}

// -----------------------------------------------------------------------------

void Session::step()
{
  m_Tracer->setTime((m_Cycle << 1) + 0);
  m_Tracer->setValue(m_SigClock.get(), "0");
  
  if (m_SimulNegEdge) {
    // external clocks go low
    // NOTE: the clocks only need to be driven explcitely when simulating negedge, otherwise
    //       the external clocks are always assumed to be at the posedge (see eg. simul_cpu.cc, clockEdge)
    for (int c : m_ExtClocks) {
      simulSetSignal_cpu(c<<1, false, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
    }
    // converge the logic
    simulCycle_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
    callback(false);
    // (traced from the second cycle, the first trace is at the first posedge)
    if (m_Cycle > 0) {
      markDirty();
      for (int i = 0; i < (int)m_WatchGroups.size(); ++i) {
        if (!m_DirtyWatchGroups[i]) continue;
        m_DirtyWatchGroups[i] = 0;
        traceGroup(m_WatchGroups[i], false);
      }
    }
  }
  
  m_Tracer->setTime((m_Cycle << 1) + 1);
  m_Tracer->setValue(m_SigClock.get(), "1");

  simulPosEdge_cpu(m_Luts, m_Brams, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);

  if (m_SimulNegEdge) {
    // external clocks go high
    // NOTE: see above note, same applies
    for (int c : m_ExtClocks) {
      simulSetSignal_cpu(c<<1, true, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
    }
  }

  // reset is high for the first 16 posedges (forced after the posedge
  // as a register reset would otherwise be overwritten by its D)
  if (m_HasReset && m_Cycle < 16) {
    simulSetSignal_cpu(m_Indices.at("reset"), m_Cycle < 15, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
  }
  simulCycle_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
  callback(true);
  // trace watches, gathering only the groups whose bits changed
  markDirty();
  for (int i = 0; i < (int)m_WatchGroups.size(); ++i) {
    if (!m_DirtyWatchGroups[i]) continue;
    m_DirtyWatchGroups[i] = 0;
    traceGroup(m_WatchGroups[i], m_Cycle == 0);
  }
  traceStep();

  ++m_Cycle;
}

// -----------------------------------------------------------------------------
