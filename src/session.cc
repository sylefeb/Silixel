// @sylefeb, simulation session shared by silixel_trace and silixel_silice
// LLM assisted reorg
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

string base_name(string str)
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

string scope_name(string str)
{
  size_t pos = str.find('[');
  size_t dpos = str.substr(0, pos).rfind('.');
  if (dpos != std::string::npos) {
    return str.substr(0, dpos);
  } else {
    return "";
  }
}

int index(string str)
{
  size_t s = str.find('[');
  size_t e = str.find(']', s);
  if (s == std::string::npos || e == std::string::npos || s >= e - 1) {
    return -1; // no index
  }
  return std::stoi(str.substr(s + 1, e - s - 1));
}

t_watch& add_watch(string signal, const map<string, int>& indices, vector<t_watch> &_watches)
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
  w.fst_handle = 0;
  w.fst_type = FST_VT_VCD_WIRE;
  _watches.push_back(w);
  return _watches.back();
}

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

void setFstScope(TraceOut& out, string scope)
{
  if (scope.empty()) {
    return;
  }
  vector<string> path;
  split(fstScope(scope), '.', path);
  for (auto node : path) {
    out.scope(node);
  }
}

void unsetFstScope(TraceOut& out, string scope)
{
  if (scope.empty()) {
    return;
  }
  vector<string> path;
  split(scope, '.', path);
  for (auto node : path) {
    out.upscope();
  }
}

// -----------------------------------------------------------------------------

// LUTs whose D output depends combinationally on the main clock
// LLM assisted <start>
static vector<bool> gatherMainClockCombDomain(const vector<t_lut>& luts, const t_clocks& clocks, const vector<int>& fanout)
{
  vector<bool> comb_domain(luts.size(), false);
  vector<int>  todo;
  for (int s : clocks.main_srcs) {
    comb_domain[s >> 1] = true;
    todo.push_back(s >> 1);
  }
  while (!todo.empty()) {
    int l = todo.back();
    todo.pop_back();
    for (int cur = fanout[l]; fanout[cur] != -1; ++cur) {
      int other = fanout[cur];
      if ((other & 1) == 0 && !comb_domain[other >> 1]) { // reads D
        comb_domain[other >> 1] = true;
        todo.push_back(other >> 1);
      }
    }
  }
  return comb_domain;
}
// LLM assisted <end>

// -----------------------------------------------------------------------------

void Session::load(string blif_path, bool silice)
{
  m_Blif   = blif_path;
  m_Silice = silice;

  /// check for the Silice reports on variables
  vector<string> silice_reports;
  if (m_Silice) {
    listSiliceReports(blif_path, silice_reports);
  }

  /// load up design
  readDesign(blif_path.c_str(), m_Luts, m_Brams, m_Outbits, m_Ones, m_Indices, m_Clocks);
  analyze(m_Luts, m_Brams, m_Outbits, m_Indices, m_Ones, m_Clocks, m_StepStarts, m_StepEnds, m_Depths);
  buildFanout(m_Luts, m_Fanout);

  /// add reset to init to ones
  m_HasReset = m_Indices.count("reset") > 0;
  if (m_HasReset) {
    m_Ones.push_back(m_Indices.at("reset"));
  }

  /// simulate
  simulInit_cpu(m_Luts, m_Brams, m_Clocks, m_StepStarts, m_StepEnds, m_Ones, m_ClockState, m_ComputeLists, m_Outputs);

  /// automatically add all outputs as watches
  if (m_Silice) {
    // selection specialized to a silice design, using the Silice reports
    addSiliceDesign(blif_path, silice_reports, m_Indices, m_Clocks, m_SiliceUnits, m_Watches);
  } else {
    // selection for any other design
    for (auto signal : m_Indices) {
      bool is_clock = false; // traced as a clock domain, or as a copy of the main clock
      for (const auto& c : m_Clocks.domains) {
        is_clock = is_clock || c.name == signal.first;
      }
      auto A = m_Clocks.aliases.find(signal.first);
      is_clock = is_clock || (A != m_Clocks.aliases.end() && A->second == 0);
      if (signal.first[0] != '$' && !is_clock) {
        auto &w = add_watch(signal.first, m_Indices, m_Watches);
        w.fst_type = FST_VT_VCD_WIRE;
      }
    }
  }
  if (m_HasReset) {
    add_watch("reset", m_Indices, m_Watches);
  }
  // single bit copies of the main clock are traced as aliases of the clock
  {
    map<string, int> group_sizes;
    for (const auto& w : m_Watches) {
      ++group_sizes[w.group_id];
    }
    vector<t_watch> kept;
    for (const auto& w : m_Watches) {
      auto A = m_Clocks.aliases.find(w.name);
      if (A != m_Clocks.aliases.end() && A->second == 0 && group_sizes[w.group_id] == 1) {
        m_MainCopies.push_back(make_pair(w.scope, w.label));
      } else {
        kept.push_back(w);
      }
    }
    m_Watches = kept;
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
  // groups that can change while the main clock is low
  vector<bool> comb_domain = gatherMainClockCombDomain(m_Luts, m_Clocks, m_Fanout);
  for (int i = 0; i < (int)m_WatchGroups.size(); ++i) {
    bool in_comb_domain = false;
    for (const auto& b : m_WatchGroups[i].bits) {
      in_comb_domain = in_comb_domain || ((b.first & 1) == 0 && comb_domain[b.first >> 1]);
    }
    if (in_comb_domain) {
      m_NegEdgeGroups.push_back(i);
    }
  }
  // the low half of a cycle is simulated if some logic reads the main clock
  m_SimulNegEdge = false;
  for (int s : m_Clocks.main_srcs) {
    m_SimulNegEdge = m_SimulNegEdge || m_Fanout[m_Fanout[s >> 1]] != -1;
  }

  // propagate the combinational logic
  simulCycle_cpu(m_Luts, m_Brams, m_Depths, m_StepStarts, m_StepEnds, m_Fanout, m_ClockState, m_ComputeLists, m_Outputs);
  // prepare the dirty bits
  prepareDirty();
}

// -----------------------------------------------------------------------------

// D/Q bits of 8 LUTs (the other bits tag the compute lists)
static const uint64_t c_DQMask = 0x0303030303030303ull;

static inline uint64_t outputsWord(const vector<uchar>& outputs, size_t w)
{
  uint64_t v = 0;
  size_t   i = w << 3;
  memcpy(&v, outputs.data() + i, min<size_t>(8, outputs.size() - i));
  return v & c_DQMask;
}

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

// gathers the bits of a dirty group, traced if changed (or if force)
void Session::traceGroup(TraceOut& out, t_watch_group& g, bool force)
{
  string& v = *g.value;
  for (const auto& b : g.bits) {
    v[b.second] = ((m_Outputs[b.first >> 1] >> (b.first & 1)) & 1) ? '1' : '0';
  }
  if (force || v != g.prev) {
    out.value(g.first->fst_handle, v.c_str());
    g.prev = v;
  }
}

// -----------------------------------------------------------------------------

void Session::trace(TraceOut& out)
{
  out.scope("top");
  // one variable per group of bits
  set<string> added;
  for (auto& w : m_Watches) {
    if (!added.count(w.group_id)) {
      added.insert(w.group_id);
      setFstScope(out, w.scope);
      w.fst_handle = out.createVar(0, w.label, max(1, m_BitCounts[w.group_id]), FST_VT_VCD_REG);
      unsetFstScope(out, w.scope);
    }
  }
  // clock domains, one variable per clock signal
  map<string, fstHandle> watched_bits;
  for (auto& w : m_Watches) {
    if (w.fst_handle && m_BitCounts[w.group_id] <= 1) {
      watched_bits[w.name] = w.fst_handle;
    }
  }
  m_FstDomains.assign(m_Clocks.domains.size(), 0);
  m_FstDomains[0] = out.createVar(0, "clock", 1, FST_VT_VCD_REG);
  for (int d = 1; d < (int)m_Clocks.domains.size(); ++d) {
    const string& name = m_Clocks.domains[d].name;
    auto W = watched_bits.find(name);
    if (W != watched_bits.end()) {
      m_FstDomains[d] = W->second;
      continue;
    }
    if (!m_FstClockSignals.count(name)) {
      setFstScope(out, scope_name(name));
      m_FstClockSignals[name] = out.createVar(0, base_name(name), 1, FST_VT_VCD_WIRE);
      unsetFstScope(out, scope_name(name));
    }
    m_FstDomains[d] = m_FstClockSignals[name];
  }
  // copies of the clocks, as aliases
  auto addClockAlias = [&](string scope, string label, int domain) {
    setFstScope(out, scope);
    out.createVar(m_FstDomains[domain], label, 1, FST_VT_VCD_WIRE);
    unsetFstScope(out, scope);
  };
  for (const auto& m : m_MainCopies) {
    addClockAlias(m.first, m.second, 0);
  }
  if (m_Silice) {
    addSiliceFstClocks(out, m_SiliceUnits, m_FstDomains);
  } else {
    // (copies of the main clock, the others are simulated and watched)
    for (auto& a : m_Clocks.aliases) {
      if (a.first == m_Clocks.domains[0].name || (m_Indices.count(a.first) && a.second != 0)) continue;
      int    bit   = index(a.first);
      string label = base_name(a.first) + (bit < 0 ? "" : "[" + to_string(bit) + "]");
      addClockAlias(scope_name(a.first), label, a.second);
    }
  }
  // source file of the units with a traced FSM, source line of each traced FSM
  if (m_Silice) {
    addSiliceFstSources(out, m_SiliceUnits);
  }
}

string Session::siliceInfo() const
{
  return ::siliceInfo(m_Blif, "top", m_SiliceUnits);
}

// -----------------------------------------------------------------------------

void Session::setSignal(int sig, bool v)
{
  simulSetSignal_cpu(sig, v, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
  m_Propagate = true;
}

void Session::callback(bool clock_high)
{
  if (!m_Callback) {
    return;
  }
  m_Propagate = false;
  m_Callback(clock_high);
  if (m_Propagate) {
    // (not simulCycle_cpu, the BRAMs already stepped)
    simulLUTs_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
    m_Propagate = false;
  }
}

void Session::step(TraceOut& out)
{
  out.time((m_Cycle << 1) + 0);
  out.value(m_FstDomains[0], "0");
  // clock low: settle the logic reading the main clock
  if (m_SimulNegEdge) {
    for (int s : m_Clocks.main_srcs) {
      simulSetSignal_cpu(s, false, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
    }
    simulLUTs_cpu(m_Luts, m_Depths, m_StepStarts, m_Fanout, m_ComputeLists, m_Outputs);
    callback(false);
    // (traced from the second cycle, the first trace is at the first posedge)
    if (m_Cycle > 0 && !m_NegEdgeGroups.empty()) {
      markDirty();
      for (int i : m_NegEdgeGroups) {
        if (!m_DirtyWatchGroups[i]) continue;
        m_DirtyWatchGroups[i] = 0;
        traceGroup(out, m_WatchGroups[i], false);
      }
    }
  }

  // posedge, then settle so that traced values are consistent
  out.time((m_Cycle << 1) + 1);
  out.value(m_FstDomains[0], "1");
  simulPosEdge_cpu(m_Luts, m_Clocks, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ClockState, m_ComputeLists, m_Outputs);
  if (m_SimulNegEdge) {
    for (int s : m_Clocks.main_srcs) {
      simulSetSignal_cpu(s, true, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
    }
  }
  // reset is high for the first 16 posedges (forced after the posedge
  // as a register reset would otherwise be overwritten by its D)
  if (m_HasReset && m_Cycle < 16) {
    simulSetSignal_cpu(m_Indices.at("reset"), m_Cycle < 15, m_Depths, (int)m_StepStarts.size(), m_Fanout, m_ComputeLists, m_Outputs);
  }
  simulCycle_cpu(m_Luts, m_Brams, m_Depths, m_StepStarts, m_StepEnds, m_Fanout, m_ClockState, m_ComputeLists, m_Outputs);
  callback(true);
  for (auto& s : m_FstClockSignals) {
    int src = m_Indices.at(s.first);
    out.value(s.second, ((m_Outputs[src >> 1] >> (src & 1)) & 1) ? "1" : "0");
  }

  // trace watches, gathering only the groups whose bits changed
  markDirty();
  for (int i = 0; i < (int)m_WatchGroups.size(); ++i) {
    if (!m_DirtyWatchGroups[i]) continue;
    m_DirtyWatchGroups[i] = 0;
    traceGroup(out, m_WatchGroups[i], m_Cycle == 0);
  }
  // trace the source file of the units, and the source line of each FSM
  if (m_Silice) {
    traceSiliceSources(out, m_SiliceUnits, m_Values, m_Cycle == 0);
  }

  ++m_Cycle;
}

// -----------------------------------------------------------------------------
