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
#include <array>

using namespace std;

#include "read.h"
#include "blif.h"

// -----------------------------------------------------------------------------

// follows buffers and inverters back to the source of a clock signal
// LLM assisted <start>
static string resolveClockSignal(
  const t_blif&           blif,
  const map<string, v2i>& signal2blif,
  string                  s,
  bool&                  _inverted)
{
  _inverted = false;
  while (true) {
    auto S = signal2blif.find(s);
    if (S == signal2blif.end() || S->second[0] != 0) {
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
*/

void buildSimulData(
  t_blif&                     _blif,     // might change (adding extra LUTs)
  vector<t_lut>&              _luts,     // output vector of LUTs (see header)
  vector<t_bram>&             _brams,    // output vector of BRAMs
  vector<pair<string, int> >& _outbits,  // output bit indices
  vector<int>&                _ones,     // which output bit start as '1'
  map<string, int>&           _indices)  // signal to LUT map
{
  /// gather output names and their source gate/latch
  map<string, v2i> signal2blif;
  // signal2blif indexes signals by names, and stores:
  // - in [0], a type 0: gates, 1: latch, 2: BRAMs, 3: inputs
  // - in [1], the index for this type in the corresponding _blif array
  // -> gates
  ForArray(_blif.gates, g) {
    signal2blif[_blif.gates[g].output] = v2i(0, g);
  }
  // -> latches
  ForArray(_blif.latches, l) {
    signal2blif[_blif.latches[l].output] = v2i(1, l);
  }
  // -> BRAMs
  ForArray(_blif.brams, b) {
    for (int i=0; i < _blif.brams[b].data_width; ++i) {
      string port = "RD_DATA[" + std::to_string(i) + "]";
      auto P = _blif.brams[b].bindings.find(port);
      if (P == _blif.brams[b].bindings.end()) {
        fprintf(stderr, "<warning> bram '%s' is disconnected\n", port.c_str());
      } else {
        signal2blif[P->second] = v2i(2,b);
      }
    }
  }
  // -> inputs
  ForArray(_blif.inputs, i) {
    signal2blif[_blif.inputs[i]] = v2i(3, i);
  }
  /// prepare to create LUTs and BRAMs
  // -> number all outputs
  // -> find register outputs that depend on other registers
  for (const auto& o : signal2blif) {
    if (o.second[0] == 1) { // latch
      // find input type
      sl_assert(signal2blif.count(_blif.latches[o.second[1]].input));
      const auto& I = signal2blif.find(_blif.latches[o.second[1]].input);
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
        signal2blif[ex] = v2i(0, g);
      }
    }
  }
  // -> clock of each BRAM port
  vector<array<string,2> > bram_clocks;
  for (const auto& b : _blif.brams) {
    array<string,2> clks;
    ForIndex(p, 2) {
      auto C = b.bindings.find(p == 0 ? "RD_CLK" : "WR_CLK");
      if (C == b.bindings.end()) {
        continue;
      }
      clks[p] = C->second;
    }
    bram_clocks.push_back(clks);
  }
  // -> create one LUT per latch
  vector<int> luts;
  vector<int> luts_clock; // latch clocking the LUT flip-flop
  for (const auto& o : signal2blif) {
    if (o.second[0] == 1) { // latch
      // find input type
      const auto& I = signal2blif.find(_blif.latches[o.second[1]].input);
      sl_assert(I != signal2blif.end());
      sl_assert(I->second[0] != 1); // other has to not be a latch
      /// create LUT for the D output (latch input)
      /// assign output to Q (latch output)
      // store indices of input (D) and output (Q)
      _indices[I->first] = (((int)luts.size()) << 1);
      _indices[o.first]  = (((int)luts.size()) << 1) + 1;
      // gate that corresponds to the lut
      luts.push_back(I->second[1]);
      luts_clock.push_back(o.second[1]);
    }
  }
  // -> create one LUT per comb output
  for (const auto& o : signal2blif) {
    if (o.second[0] != 1) { // not latch
      // check if the output is already assigned
      if (_indices.count(o.first)) {
        continue;
      }
      /// create LUT for the D output
      // store index
      _indices[o.first] = (((int)luts.size()) << 1);
      if (o.second[0] == 0) {
        luts.push_back(o.second[1]); // gate that corresponds to the lut
        luts_clock.push_back(-1);
      } else if (o.second[0] == 2) {
        luts.push_back(-1); // external lut
        luts_clock.push_back(-1);
      } else if (o.second[0] == 3) {
        luts.push_back(-1); // external lut
        luts_clock.push_back(-1);
      } else {
        fprintf(stderr, "<error> unexpected\n");
      }
    }
  }  
  /// track external clocks (driven from an input)
  set<int> ext_clocks;
  /// instantiate LUTs  
  ForArray(luts, lg) {
    int g = luts[lg];
    _luts.push_back(t_lut());
    ForIndex(i, 4) {
      _luts.back().inputs[i] = -1;
    }
    // clock
    _luts.back().is_clock = false;
    if (luts_clock[lg] != -1) {
      const auto& l = _blif.latches[luts_clock[lg]];
      bool inv;
      string clk = resolveClockSignal(_blif, signal2blif, l.clock, inv);
      auto C = signal2blif.find(clk);
      if (C == signal2blif.end()) {
        fprintf(stderr, "<error> unknown clock '%s'\n", clk.c_str());
        exit (-1);
      }
      if (C->second[0] != 1 && C->second[0] != 3) {
        //                     ^^ NOTE: this is because external clocks are inputs, and are combinational
        //                              even though as Silixel drives them they'll be well behaved
        fprintf(stderr, "<error> clock is not a latch nor an input?'%s'\n", clk.c_str());
        exit (-1);
      }    
      // sanity check latch type
      if (l.type != "re" && l.type != "fe") {
        fprintf(stderr, "<error> latch '%s' of type '%s' is not supported (only re, fe)\n", l.output.c_str(), l.type.c_str());
        exit(-1);
      }
      bool neg = (l.type == "fe");
      auto I   = _indices.find(clk);
      if (I == _indices.end()) {
        fprintf(stderr, "<error> unknown clock '%s'\n", clk.c_str());
        exit (-1);
      }
      if (((I->second)&1) == 0 && C->second[0] != 3) { 
        //                        ^^ same as above note, external clocks are 'well-behaved' inputs
        fprintf(stderr, "<error> combinational clock '%s'\n", clk.c_str());
        exit (-1);
      }
      uint clk_id = (((I->second)>>1)<<1) | (neg^inv);
      _luts.back().clock = clk_id;
      if (C->second[0] == 3) {
        if (neg^inv) {
          fprintf(stderr, "<error> main clock negedge is used '%s'\n", clk.c_str());
          exit (-1);
        }
        ext_clocks.insert(clk_id);
      }
    } else {
      _luts.back().clock = -1;
    }
    // config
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
  // -> tag all LUTs that are used as clocks
  ForArray(_luts,l) {
    int clk_id = _luts[l].clock;
    if (clk_id > -1) {
      int other = ((uint)clk_id) >> 1;
      _luts[other].is_clock = true;
    }
  }
  /// instantiate BRAMs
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
    // -> clocks
    _brams.back().rd_clock = -1;
    _brams.back().wr_clock = -1;
    ForIndex(p, 2) {      
      // find the clock signal
      bool neg;
      string clk = resolveClockSignal(_blif, signal2blif, bram_clocks[bi][p], neg);
      neg ^= (p == 0) ? b.rclk_neg : b.wclk_neg; // apply BRAM clock config     
      auto S = signal2blif.find(clk);
      if (S == signal2blif.end()) {
        continue;
      }
      if (S->second[0] == 0 && _blif.gates[S->second[1]].inputs.empty()) {
        continue; // constant
      }
      if (S->second[0] == 0) {
        fprintf(stderr, "<error> BRAM uses combinational clock '%s'\n", clk.c_str());
        exit (-1);
      }
      if (S->second[0] == 2) {
        fprintf(stderr, "<error> BRAM uses a BRAM output as clock '%s'\n", clk.c_str());
        exit (-1);
      }
      // find the index of the clock
      auto I = _indices.find(clk);
      if (I == _indices.end()) {
        fprintf(stderr, "<error> unknown clock '%s'\n", clk.c_str());
        exit (-1);
      }
      if (((I->second)&1) == 0 && S->second[0] != 3) {
        fprintf(stderr, "<error> combinational clock '%s'\n", clk.c_str());
        exit (-1);
      }
      _luts[((I->second)>>1)].is_clock = true;
      uint clk_id = (((I->second)>>1)<<1) | neg;
      if ( p == 0 ) {
        _brams.back().rd_clock = clk_id;
      } else {
        _brams.back().wr_clock = clk_id;
      }
      if (S->second[0] == 3) {
        if (neg) {
          fprintf(stderr, "<error> main clock negedge is used '%s'\n", clk.c_str());
          exit (-1);
        }
        ext_clocks.insert(clk_id);
      }
    }
    // check the BRAM has a read clock, we don't support any other case
    if (_brams.back().rd_clock == -1 && !_brams.back().rd_data.empty()) {
      fprintf(stderr, "<error> bram '%s' has an asynchronous read port\n", b.name.c_str());
      exit(-1);
    }
  }
  // outbits
  for (auto op : _blif.outputs) {
    auto I = _indices.find(op);
    if (I == _indices.end()) {
      fprintf(stderr, "<warning> outport '%s' disconnected\n", op.c_str());
    } else {
      _outbits.push_back(make_pair(op, I->second));
    }
  }
  // latches initializing to one
  for (const auto& l : _blif.latches) {
    if (l.init == "1") {
      auto I = _indices.find(l.output);
      sl_assert(I != _indices.end());
      _ones.push_back(I->second);
    }
  }
  // set all external clocks to one  
  for (const auto& c : ext_clocks) {
    _ones.push_back(c);
  }
  // checks
  // -> warning on number of external clocks
  if (ext_clocks.size() > 1) {
    fprintf(stderr, "<warning> the design has multiple external clock inputs\n");
  }
  // -> clock cycles (and deepest clock-to-clock dependency)
  int max_clock_dep_depth = 0;
  ForArray(_luts,l) {
    int depth = 0;
    int current = l;
    while (current != -1) {
      int clk_id = _luts[current].clock;
      if (clk_id > -1) {
        current = ((uint)clk_id)>>1;
        if (depth > (int)_luts.size()) { // trapped in a cycle
          fprintf(stderr, "<error> cyclic clocks!\n");
          exit (-1);
        }
        ++ depth;
      } else {
        current = -1;
      }
    }
    max_clock_dep_depth = std::max(max_clock_dep_depth,depth);
  }
  fprintf(stderr, "<info> max clock dependency depth : %d\n", max_clock_dep_depth);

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
  map<string, int>&           _indices)
{
  t_blif blif;
  // parse the blif file
  parse(path, blif);
  // implement the double data rate outputs with gates and latches
  lowerODDRs(blif);
  // build the design datastructure
  buildSimulData(blif, _luts, _brams, _outbits, _ones, _indices);
}

// -----------------------------------------------------------------------------
