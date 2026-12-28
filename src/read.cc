// @sylefeb 2022-01-04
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

#include <LibSL/LibSL.h>

#include <cstdlib>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iostream>
#include <limits>
#include <algorithm>
#include <string>
#include <sstream>
#include <set>

using namespace std;

#include "read.h"
#include "blif.h"

// -----------------------------------------------------------------------------
/*
  From a read blif file, prepares a data-structure for simulation
  The blif file contains:
  - gates, which are LUT4s
  - latches, which indicate a flip-flop

  In most cases, a latch corresponds to the output of a gate, so it is
  simply a matter of connecting to the Q output of the corresponding gate.
  There are cases however where latches are chained, or capture a primary
  input or a BRAM output directly. This requires us to
  instantiate gates to implement the flip-flops (since we only simulate
  gates). These gates are passthrough, and only their Q output is used,
  see tag [extra gates] in comments below.

  Each latch belongs to a clock domain (see t_clocks). Clock signals are
  followed through buffers and inverters to their source: a primary input
  (main clock), the Q output of a latch (Q domain) or any other signal
  (D domain). The main clock is also simulated as an input, so that logic
  can read its level (see t_clocks::main_srcs).
*/

// follows buffers and inverters back to the source of a clock signal
// LLM assisted <start>
static string resolveClockSignal(
  const t_blif&           blif,
  const map<string, v2i>& output2src,
  string                  s,
  bool&                  _inverted)
{
  _inverted = false;
  while (true) {
    auto S = output2src.find(s);
    if (S == output2src.end() || S->second[0] != 0) {
      break; // not a gate
    }
    const auto& g = blif.gates[S->second[1]];
    if (g.inputs.size() != 1) {
      break;
    }
    ushort cfg = lut_config(g.config_strings) & 3;
    if (cfg == 1) {
      _inverted = !_inverted; // inverter
    } else if (cfg != 2) {
      break;                  // constant
    }
    s = g.inputs[0];
  }
  return s;
}
// LLM assisted <end>

void buildSimulData(
  t_blif&                     _blif,    // might change (adding extra LUTs)
  vector<t_lut>&              _luts,    // output vector of LUTs (see header)
  vector<t_bram>&             _brams,   // output vector of BRAMs
  vector<pair<string, int> >& _outbits, // output bit indices
  vector<int>&                _ones,    // which output bit start as '1'
  map<string, int>&           _indices, // signal to LUT map
  t_clocks&                   _clocks)  // clock domains
{
  // gather output names and their source gate/latch
  map<string, v2i> output2src;
  // -> gates
  ForArray(_blif.gates, g) {
    output2src[_blif.gates[g].output] = v2i(0, g);
  }
  // -> latches
  ForArray(_blif.latches, l) {
    output2src[_blif.latches[l].output] = v2i(1, l);
  }
  // -> BRAMs
  ForArray(_blif.brams, b) {
    for (int i=0; i < _blif.brams[b].data_width; ++i) {
      string port = "RD_DATA[" + std::to_string(i) + "]";
      auto P = _blif.brams[b].bindings.find(port);
      if (P == _blif.brams[b].bindings.end()) {
        fprintf(stderr, "<warning> bram '%s' is disconnected\n", port.c_str());
      } else {
        output2src[P->second] = v2i(2,b);
      }
    }
  }
  // -> inputs
  ForArray(_blif.inputs, i) {
    output2src[_blif.inputs[i]] = v2i(3, i);
  }
  // number all outputs
  // prepare to create luts
  // -> find register outputs that depend on other registers
  for (const auto& o : output2src) {
    if (o.second[0] == 1) { // latch
      // find input type
      sl_assert(output2src.count(_blif.latches[o.second[1]].input));
      const auto& I = output2src.find(_blif.latches[o.second[1]].input);
      if (I->second[0] != 0) {
        // input of this latch is not a gate: the output (Q) of an earlier
        // latch, a BRAM output or a primary input
        // we need a pass-through gate to do that      [extra gates]
        int g = (int)_blif.gates.size();
        _blif.gates.push_back(t_gate_nfo());
        _blif.gates.back().config_strings.push_back(make_pair("1", "1"));
        _blif.gates.back().inputs.push_back(I->first);
        string ex = "$extra$" + I->first; // internal net (not traced)
        _blif.gates.back().output = ex;
        _blif.latches[o.second[1]].input = ex;
        output2src[ex] = v2i(0, g);
      }
    }
  }
  // LLM assisted <start>
  // clock domains
  // -> main clock: primary inputs clocking latches
  set<string> main_clocks;
  for (const auto& l : _blif.latches) {
    bool inv;
    string base = resolveClockSignal(_blif, output2src, l.clock, inv);
    auto S = output2src.find(base);
    if (S != output2src.end() && S->second[0] == 3) {
      main_clocks.insert(base);
    }
  }
  if (main_clocks.empty() && output2src.count("clock")) {
    main_clocks.insert("clock");
  }
  if (main_clocks.size() > 1) {
    fprintf(stderr, "<warning> several input clocks, all simulated as the main clock\n");
  }
  _clocks.domains.clear();
  _clocks.aliases.clear();
  _clocks.domains.push_back(t_clock());
  _clocks.domains[0].name = main_clocks.empty() ? "clock" : *main_clocks.begin();
  // -> domain of a clock signal, created if new
  map<pair<string, bool>, int> domain_ids;
  // --- lambda
  auto domainOf = [&](string clock, bool inverted) -> int {
    bool inv;
    string base = resolveClockSignal(_blif, output2src, clock, inv);
    inv = inv ^ inverted;
    if (main_clocks.count(base)) {
      if (inv) {
        fprintf(stderr, "<warning> falling edge of '%s' simulated as rising edge\n", base.c_str());
      }
      return 0;
    }
    auto D = domain_ids.find(make_pair(base, inv));
    if (D != domain_ids.end()) {
      return D->second;
    }
    auto S = output2src.find(base);
    if (S == output2src.end()) {
      fprintf(stderr, "<warning> unknown clock '%s', simulated as the main clock\n", base.c_str());
      return 0;
    }
    t_clock c;
    c.name     = base;
    c.inverted = inv;
    c.q_domain = (S->second[0] == 1); // Q of a latch
    if (!c.q_domain) {
      fprintf(stderr, "<warning> clock '%s' is not a register output, its edges are seen one cycle late\n", base.c_str());
    }
    int d = (int)_clocks.domains.size();
    _clocks.domains.push_back(c);
    domain_ids[make_pair(base, inv)] = d;
    return d;
  };
  // --- lambda end
  // -> domain of each latch
  vector<int> latch_domains;
  for (const auto& l : _blif.latches) {
    if (l.type != "re" && l.type != "fe") {
      fprintf(stderr, "<error> latch '%s' of type '%s' is not supported (only re, fe)\n",
        l.output.c_str(), l.type.c_str());
      exit(-1);
    }
    latch_domains.push_back(domainOf(l.clock, l.type == "fe"));
  }
  // LLM assisted <end>
  // -> domain of each BRAM port (main clock if not clocked by a signal)
  vector<v2i> bram_domains;
  for (const auto& b : _blif.brams) {
    v2i bd(0, 0);
    ForIndex(p, 2) {
      auto C = b.bindings.find(p == 0 ? "RD_CLK" : "WR_CLK");
      if (C == b.bindings.end()) {
        continue;
      }
      bool inv;
      string base = resolveClockSignal(_blif, output2src, C->second, inv);
      auto S = output2src.find(base);
      if (S == output2src.end()) {
        continue;
      }
      if (S->second[0] == 0 && _blif.gates[S->second[1]].inputs.empty()) {
        continue; // constant
      }
      bd[p] = domainOf(C->second, false);
    }
    bram_domains.push_back(bd);
  }
  // -> signals copying a clock
  for (const auto& o : output2src) {
    if (o.second[0] == 1) continue;
    bool inv;
    string base = resolveClockSignal(_blif, output2src, o.first, inv);
    if (inv) {
      continue;
    }
    if (main_clocks.count(base)) {
      _clocks.aliases[o.first] = 0;
    } else {
      auto D = domain_ids.find(make_pair(base, false));
      if (D != domain_ids.end()) {
        _clocks.aliases[o.first] = D->second;
      }
    }
  }
  // -> signals depending combinationally on the main clock
  set<string> main_cone(main_clocks.begin(), main_clocks.end());
  {
    map<string, vector<int> > readers;
    ForArray(_blif.gates, g) {
      for (const auto& i : _blif.gates[g].inputs) {
        readers[i].push_back(g);
      }
    }
    vector<string> todo(main_clocks.begin(), main_clocks.end());
    while (!todo.empty()) {
      string s = todo.back();
      todo.pop_back();
      auto R = readers.find(s);
      if (R == readers.end()) continue;
      for (int g : R->second) {
        if (main_cone.insert(_blif.gates[g].output).second) {
          todo.push_back(_blif.gates[g].output);
        }
      }
    }
  }
  // -> create one LUT per latch
  vector<int> lut_gates;
  vector<int> lut_domains;
  for (const auto& o : output2src) {
    if (o.second[0] == 1) { // latch
      // find input type
      const auto& I = output2src.find (_blif.latches[o.second[1]].input);
      sl_assert(I != output2src.end());
      sl_assert(I->second[0] != 1); // other has to not be a latch
      /// create LUT for the D output (latch input)
      /// assign output to Q (latch output)
      // store indices of input (D) and output (Q)
      _indices[I->first] = (((int)lut_gates.size()) << 1);
      _indices[o.first]  = (((int)lut_gates.size()) << 1) + 1;
      // gate that corresponds to the lut
      lut_gates.push_back(I->second[1]);
      lut_domains.push_back(latch_domains[o.second[1]]);
    }
  }
  // -> create one LUT per comb output
  for (const auto& o : output2src) {
    if (o.second[0] != 1) { // not latch
      // check if the output is already assigned
      if (_indices.count(o.first)) {
        continue;
      }
      /// create LUT for the D output
      // store index
      _indices[o.first] = (((int)lut_gates.size()) << 1);
      if (o.second[0] == 0) {
        lut_gates.push_back(o.second[1]); // gate that corresponds to the lut
      } else if (o.second[0] == 2) {
        lut_gates.push_back(-1); // external lut
      } else if (o.second[0] == 3) {
        lut_gates.push_back(-1); // external lut
      } else {
        fprintf(stderr, "<error> unexpected\n");
      }
      lut_domains.push_back(0);
    }
  }
  // -> connect BRAMs to design
  ForArray(_blif.brams, bi) {
    const auto& b = _blif.brams[bi];
    _brams.push_back(t_bram());
    _brams.back().name     = b.name;
    _brams.back().data     = b.data;
    // -> SIZE*WIDTH bits (zeros without INIT)
    uint32_t nbits = (uint32_t)b.size * (uint32_t)b.data_width;
    if (_brams.back().data.bitsize() == 0) {
      _brams.back().data = uintX(nbits);
    } else if (_brams.back().data.bitsize() != nbits) {
      fprintf(stderr, "<warning> bram '%s' has %d init bits, expected %d\n",
        b.name.c_str(), _brams.back().data.bitsize(), nbits);
    }
    _brams.back().rd_clock = bram_domains[bi][0];
    _brams.back().wr_clock = bram_domains[bi][1];
    // -> list what to connect
    vector< tuple<string, uint, vector<int>* > > ports_width;
    ports_width.push_back(make_tuple("RD_ADDR", b.addr_width, &_brams.back().rd_addr));
    ports_width.push_back(make_tuple("RD_DATA", b.data_width, &_brams.back().rd_data));
    ports_width.push_back(make_tuple("WR_ADDR", b.addr_width, &_brams.back().wr_addr));
    ports_width.push_back(make_tuple("WR_DATA", b.data_width, &_brams.back().wr_data));
    ports_width.push_back(make_tuple("WR_EN",   b.data_width, &_brams.back().wr_en));
    // -> check and connect
    for (auto &pw : ports_width) {
      for (int i=0; i < (int)get<1>(pw); ++i) {
        string port = get<0>(pw) + "[" + std::to_string(i) + "]";
        auto P = b.bindings.find(port);
        if (P == b.bindings.end()) {
          fprintf(stderr, "<warning> bram '%s' is disconnected\n", port.c_str());
        } else {
          auto I = _indices.find(P->second);
          if (I == _indices.end()) {
            fprintf(stderr, "<error> bram '%s' is connected to unkown '%s'\n", port.c_str(), P->second.c_str());
            exit(-1);
          } else {
            // std::cerr << P->first << " " << I->second << '\n';
            get<2>(pw)->push_back(I->second);
          }
        }
      }
    }
  }
  // -> instantiate LUTs
  ForArray(lut_gates, lg) {
    int g = lut_gates[lg];
    _luts.push_back(t_lut());
    ForIndex(i, 4) {
      _luts.back().inputs[i] = -1;
    }
    _luts.back().clock = lut_domains[lg];
    if (g == -1) {
      _luts.back().cfg = 0;
      _luts.back().external = true; // TODO FIXME: merge with above!!!
    } else {
      _luts.back().cfg = lut_config(_blif.gates[g].config_strings);
      _luts.back().external = false;
      int i = 4 - (int)_blif.gates[g].inputs.size();
      for (auto inp : _blif.gates[g].inputs) {
        auto I = _indices.find(inp);
        if (I == _indices.end()) {
          fprintf(stderr, "<warning> input '%s' disconnected\n", inp.c_str());
        } else {
          _luts.back().inputs[i++] = I->second;
        }
      }
    }
  }

  for (auto op : _blif.outputs) {
    auto I = _indices.find(op);
    if (I == _indices.end()) {
      fprintf(stderr, "<warning> outport '%s' disconnected\n", op.c_str());
    } else {
      _outbits.push_back(make_pair(op, I->second));
    }
  }

  for (const auto& l : _blif.latches) {
    if (l.init == "1") {
      auto I = _indices.find(l.output);
      sl_assert(I != _indices.end());
      _ones.push_back(I->second);
    }
  }
  // LLM assisted <start>
  // main clock inputs, 1 unless the simulation toggles them
  _clocks.main_srcs.clear();
  for (const auto& c : main_clocks) {
    auto I = _indices.find(c);
    if (I != _indices.end() && _luts[I->second >> 1].external) {
      _clocks.main_srcs.push_back(I->second);
      _ones.push_back(I->second);
    }
  }
  // finalize clock domains
  // -> source signals
  map<string, int> latch_of_output;
  ForArray(_blif.latches, l) {
    latch_of_output[_blif.latches[l].output] = l;
  }
  for (int d = 1; d < (int)_clocks.domains.size(); ++d) {
    auto& c = _clocks.domains[d];
    auto I = _indices.find(c.name);
    if (I == _indices.end()) {
      fprintf(stderr, "<error> clock '%s' is not simulated\n", c.name.c_str());
      exit(-1);
    }
    if (main_cone.count(c.name)) {
      // (D domains are sampled at the posedges of the main clock only)
      fprintf(stderr, "<error> clock '%s' is gated by the main clock, not supported\n", c.name.c_str());
      exit(-1);
    }
    c.src = I->second;
    if (c.q_domain) {
      c.src_domain = latch_domains[latch_of_output.at(c.name)];
    }
    if (!c.inverted) {
      _clocks.aliases[c.name] = d;
    }
  }
  // -> order domains after their source domain
  vector<int> order(1, 0);
  vector<int> new_index(_clocks.domains.size(), -1);
  new_index[0] = 0;
  bool progress = true;
  while (progress) {
    progress = false;
    for (int d = 1; d < (int)_clocks.domains.size(); ++d) {
      if (new_index[d] < 0 && new_index[_clocks.domains[d].src_domain] >= 0) {
        new_index[d] = (int)order.size();
        order.push_back(d);
        progress = true;
      }
    }
  }
  if (order.size() != _clocks.domains.size()) {
    fprintf(stderr, "<error> clock loop, a clock depends on itself\n");
    exit(-1);
  }
  vector<t_clock> domains;
  for (int d : order) {
    domains.push_back(_clocks.domains[d]);
    domains.back().src_domain = new_index[domains.back().src_domain];
  }
  _clocks.domains = domains;
  for (auto& l : _luts) {
    l.clock = new_index[l.clock];
  }
  for (auto& b : _brams) {
    b.rd_clock = new_index[b.rd_clock];
    b.wr_clock = new_index[b.wr_clock];
  }
  for (auto& a : _clocks.aliases) {
    a.second = new_index[a.second];
  }
  // -> report
  vector<int> num_regs(_clocks.domains.size(), 0);
  for (int d : latch_domains) {
    ++num_regs[new_index[d]];
  }
  fprintf(stderr, "clock domains:\n");
  ForArray(_clocks.domains, d) {
    const auto& c = _clocks.domains[d];
    fprintf(stderr, "  %d: %s%s, %d registers", (int)d, c.inverted ? "~" : "", c.name.c_str(), num_regs[d]);
    if (d > 0) {
      fprintf(stderr, ", %s from domain %d", c.q_domain ? "register" : "combinational", c.src_domain);
    }
    fprintf(stderr, "\n");
  }
  // LLM assisted <end>
  /// DEBUG
#if 0
  map<int, string> reverse_indices;
  for (auto& idc : _indices) {
    reverse_indices[idc.second] = idc.first;
  }
  for (int l = 0; l < _luts.size(); ++l) {
    fprintf(stderr,"LUT %3d (%s), cfg:%4x, inputs: %4d %4d %4d %4d ext:%d\n",
      l<<1, reverse_indices.at(l<<1).c_str(), _luts[l].cfg,
      _luts[l].inputs[0], _luts[l].inputs[1],
      _luts[l].inputs[2], _luts[l].inputs[3],
      _luts[l].external);
  }
#endif
}

// -----------------------------------------------------------------------------

/*
  Implements each silixel_oddr with two latches q0, q1 capturing D0 and D1 on
  the rising edge of C, and a mux Q = C ? q0 : q1. Each latch gets a
  pass-through gate on its input, as D0/D1 may come from a latch, an input or
  a constant.
*/
static void lowerODDRs(t_blif& _blif)
{
  // --- lambda
  auto passThrough = [&](string input, string output) {
    _blif.gates.push_back(t_gate_nfo());
    _blif.gates.back().config_strings.push_back(make_pair("1", "1"));
    _blif.gates.back().inputs.push_back(input);
    _blif.gates.back().output = output;
  };
  // --- lambda end
  for (const auto& o : _blif.oddrs) {
    const char *ports[4] = { "C", "D0", "D1", "Q" };
    bool connected = true;
    ForIndex(p, 4) {
      if (!o.bindings.count(ports[p])) {
        fprintf(stderr, "<warning> silixel_oddr port '%s' is disconnected, cell ignored\n", ports[p]);
        connected = false;
      }
    }
    if (!connected) {
      continue;
    }
    string q  = o.bindings.at("Q");
    // ('$' prefix: internal signals, not traced)
    string q0 = "$oddr$q0$" + q;
    string q1 = "$oddr$q1$" + q;
    // -> one latch per half cycle
    ForIndex(h, 2) {
      string d = "$oddr$d" + to_string(h) + "$" + q;
      passThrough(o.bindings.at(h == 0 ? "D0" : "D1"), d);
      t_latch_nfo l;
      l.input  = d;
      l.output = h == 0 ? q0 : q1;
      l.type   = "re";
      l.clock  = o.bindings.at("C");
      l.init   = "0";
      _blif.latches.push_back(l);
    }
    // -> output mux, inputs C q0 q1 (rows enumerated, lut_config reads '-' as 0)
    _blif.gates.push_back(t_gate_nfo());
    auto& mux = _blif.gates.back();
    for (auto row : { "110", "111", "001", "011" }) {
      mux.config_strings.push_back(make_pair(row, "1"));
    }
    mux.inputs = { o.bindings.at("C"), q0, q1 };
    mux.output = q;
  }
}

// -----------------------------------------------------------------------------

/*
  Reads the design from a BLIF file
*/
void readDesign(
  const char                  *path,
  vector<t_lut>&              _luts,
  vector<t_bram>&             _brams,
  vector<pair<string, int> >& _outbits,
  vector<int>&                _ones,
  map<string, int>&           _indices,
  t_clocks&                   _clocks)
{
  t_blif blif;
  // parse the blif file
  parse(path, blif);
  // implement the double data rate outputs with gates and latches
  lowerODDRs(blif);
  // build the design datastructure
  buildSimulData(blif, _luts, _brams, _outbits, _ones, _indices, _clocks);
}

// -----------------------------------------------------------------------------
