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
#include "simul_cpu.h"

// -----------------------------------------------------------------------------

// forward def
void simulPosEdgeAll_cpu(const vector<t_lut>&  luts, vector<uchar>& _outputs);

// -----------------------------------------------------------------------------

static inline void simulLUT_cpu(
  int                   l,
  const vector<t_lut>&  luts,
  vector<uchar>&       _outputs)
{
  // read inputs
  unsigned short cfg_idx = 0;
  for (int i = 0; i < 4; ++i) {
    if (luts[l].inputs[i] > -1) {
      int lut      = luts[l].inputs[i] >> 1;
      int q_else_d = luts[l].inputs[i] & 1;
      uchar bit    = (_outputs[lut] >> q_else_d) & 1;
      cfg_idx |= bit ? (1 << (3 - i)) : 0;
    }
  }
  // update outputs
  uchar new_value = (luts[l].cfg >> cfg_idx) & 1;
  if (new_value) _outputs[l] |= 1;
  else           _outputs[l] &= 0xfffffffe;
}

// -----------------------------------------------------------------------------

// add LUT fanout to the compute lists
static inline void addFanout(
  int                   l,
  int                   q_else_d,
  const vector<uchar>&  depths,
  int                   numdepths,
  const vector<int>&    fanout,
  vector<int>&         _computelists,
  vector<uchar>&       _outputs
) {
  int cur   = fanout[l];
  int other = fanout[cur];
  while (other != -1) {
    int other_lut = other >> 1;
    if (q_else_d == (other&1)) { // other uses D/Q input
      if ((_outputs[other_lut] & 4) == 0) { // not yet inserted
        _outputs[other_lut] |= 4; // tag as inserted
        // insert in comb. depth compute list
        int dpt = depths[other_lut];
        int cls = _computelists[dpt];
        int idx = _computelists[cls]++;
        _computelists[cls + 1 + idx] = other_lut;
      }
    }
    ++cur;
    other = fanout[cur];
  }
}

// -----------------------------------------------------------------------------

static inline void simulLUT_cpu(
  int                   l,
  const vector<t_lut>&  luts,
  const vector<uchar>&  depths,
  int                   numdepths,
  const vector<int>&    fanout,
  vector<int>&         _computelists,
  vector<uchar>&       _outputs)
{
  // skip externals
  if (luts[l].external) {
    return;
  }
  // read inputs
  unsigned short cfg_idx = 0;
  for (int i = 0; i < 4; ++i) {
    if (luts[l].inputs[i] > -1) {
      int lut      = luts[l].inputs[i] >> 1;
      int q_else_d = luts[l].inputs[i] & 1;
      uchar bit    = (_outputs[lut] >> q_else_d)&1;
      cfg_idx |= bit ? (1 << (3 - i)) : 0;
    }
  }
  // update outputs
  uchar new_value = (luts[l].cfg >> cfg_idx) & 1;
  if ((_outputs[l]&1) != new_value) {
    if (new_value) _outputs[l] |=  1;
    else           _outputs[l] &= ~1;
    // fprintf(stderr, "LUT %d changed (new:%d)\n",l<<1,new_value);
    // add fanout to compute list
    addFanout(l, 0, depths, numdepths, fanout, _computelists, _outputs);
    // add this LUT to posedge list
    if ((_outputs[l] & 8) == 0) { // not yet inserted
      _outputs[l] |= 8; // tag as inserted
      // insert in posedge compute list
      int dpt = numdepths;
      int cls = _computelists[dpt];
      int idx = _computelists[cls]++;
      _computelists[cls + 1 + idx] = l;
    }
  }
  // reset inserted flag (preserve posedge flag)
  _outputs[l] &= 3|8;
}

// -----------------------------------------------------------------------------

void simulBRAMS_cpu(
  vector<t_bram>&      _brams,
  const vector<uchar>&  depths,
  int                   numdepths,
  const vector<int>&    fanout,
  const t_clock_state&  clock_state,
  vector<int>&         _computelists,
  vector<uchar>&       _outputs)
{
  // process BRAMs
  for (auto &bram : _brams) {
    bool rd_fired = clock_state.fired[bram.rd_clock] != 0;
    bool wr_fired = clock_state.fired[bram.wr_clock] != 0;
    // make rd_addr
    uint rd_addr = 0;
    for (int i=0;i < bram.rd_addr.size();++i) {
      int b        = bram.rd_addr[i];
      int lut      = b >> 1;
      int q_else_d = b & 1;
      uint bit     = ((_outputs[lut] >> q_else_d) & 1) ? 1 : 0;
      rd_addr      = rd_addr | (bit << i);
    }
    // make wr_addr
    uint wr_addr = 0;
    for (int i=0;i < bram.wr_addr.size();++i) {
      int b        = bram.wr_addr[i];
      int lut      = b >> 1;
      int q_else_d = b & 1;
      uint bit     = ((_outputs[lut] >> q_else_d) & 1) ? 1 : 0;
      wr_addr      = wr_addr | (bit << i);
    }
    // DEBUG
    uint32_t dbg_rdata = 0;
    uint32_t dbg_wdata = 0;
    uint32_t dbg_wen   = 0;
    for (int i=0;i < bram.rd_data.size();++i) {
      int  o    = bram.data.bitsize() - (int)(rd_addr * bram.rd_data.size());
      bool bitr = bram.data.get(o - 1 - i);
      dbg_rdata = dbg_rdata | ((bitr?1:0) << i);
      if (!bram.wr_data.empty()) {
        int  bw    = bram.wr_data[i];
        uint bit_w = (_outputs[bw >> 1] >> (bw & 1)) & 1;
        dbg_wdata  = dbg_wdata | ((bit_w?1:0) << i);
        int  be    = bram.wr_en[i];
        uint bit_e = (_outputs[be >> 1] >> (be & 1)) & 1;
        dbg_wen    = dbg_wen | ((bit_e?1:0) << i);
      }
    }
    // fetch and set rd_data
    for (int i=0;rd_fired && i < bram.rd_data.size();++i) {
      int  o        = bram.data.bitsize() - (int)(rd_addr * bram.rd_data.size());
      bool bit      = bram.data.get(o - 1 - i);
      int  b        = bram.rd_data[i];
      int  lut      = b >> 1;
      int  q_else_d = b & 1;
      if (bit) {
        _outputs[lut] |=  0b11;
      } else {
        _outputs[lut] &= ~0b11;
      }
      // add fanout to compute list
      addFanout(lut, 0, depths, numdepths, fanout, _computelists, _outputs);
      addFanout(lut, 1, depths, numdepths, fanout, _computelists, _outputs);
    }
    // get wr_data and store
    if (wr_fired && !bram.wr_data.empty()) {
      for (int i=0;i < bram.wr_data.size();++i) {
        int  o        = bram.data.bitsize() - (int)(wr_addr * bram.rd_data.size());
        int  bw       = bram.wr_data[i];
        uint bit_w    = (_outputs[bw >> 1] >> (bw & 1)) & 1;
        int  be       = bram.wr_en[i];
        uint bit_e    = (_outputs[be >> 1] >> (be & 1)) & 1;
        if (bit_e) {
          bram.data.set(o - 1 - i, bit_w != 0);
        }
      }
    }
    // report
    // fprintf(stderr, "- bram %s @%08x = %08x w:@%08x=%08x(%08x)\n", bram.name.c_str(), rd_addr, dbg_rdata, wr_addr, dbg_wdata, dbg_wen);
  }
}

// -----------------------------------------------------------------------------

void simulInit_cpu(
  const vector<t_lut>&   luts,
  vector<t_bram>&       _brams,
  const t_clocks&        clocks,
  const vector<int>&     step_starts,
  const vector<int>&     step_ends,
  const vector<int>&     ones,
  t_clock_state&        _clock_state,
  vector<int>&          _computelists,
  vector<uchar>&        _outputs)
{
  // zero all clock domains fired status
  _clock_state.fired.assign(clocks.domains.size(), 0); // Q domain
  _clock_state.prev .assign(clocks.domains.size(), 2); // D domain prev 2:unkown
  _clock_state.fired[0] = 1; // main clock has fired
  _outputs.resize(luts.size(),0);
  // initialize ones
  for (int o = 0; o < ones.size(); ++o) {
    _outputs[ones[o] >> 1] |= 1 << (ones[o] & 1);
  }
  // resolve const cells
  for (int cy = 0; cy < 2; ++cy) { // those which are const, and then those that only depend on consts
    for (int l = step_starts[0]; l <= step_ends[0]; ++l) {
      simulLUT_cpu(l, luts, _outputs);
    }
    simulPosEdgeAll_cpu(luts, _outputs);
  }
  // initialize ones
  // Why a second time? Some of these registers may have been cleared after const resolve
  for (int o = 0; o < ones.size(); ++o) {
    _outputs[ones[o] >> 1] |= 1 << (ones[o] & 1);
  }
  // computelists
  int cpl_sz = (int)step_starts.size()+1; // header, one index per depth + 1 for posedge
  for (int d = 0; d < step_starts.size(); ++d) {
    int num = step_ends[d] - step_starts[d] + 1; // max entries in list for this depth
    cpl_sz += num + 1; // +1 for list length
  }
  cpl_sz += (int)luts.size() + 1; // final list for posedge
  _computelists.resize(cpl_sz,0);
  int offset = (int)step_starts.size()+1; // header, one index per depth + 1 for posedge
  for (int d = 0; d < step_starts.size(); ++d) {
    _computelists[d] = offset; // header, start of list (first entry is length)
    int num = step_ends[d] - step_starts[d] + 1; // max entries in list for this depth
    offset += num + 1; // +1 for list length
  }
  _computelists[step_starts.size()] = offset; // final list for posedge
  // -> initially we put all LUTs in the computelist
  for (int d = 0; d < (int)step_starts.size() ; ++d) {
    int cls = _computelists[d];
    // fill-in list
    for (int l = step_starts[d]; l <= step_ends[d]; ++l) {
      int idx = _computelists[cls]++;
      sl_assert(cls + 1 + idx < _computelists.size());
      _computelists[cls + 1 + idx] = l;
    }
  }
  {
    int cls = _computelists[step_starts.size()];
    for (int l = 0; l < luts.size(); ++l) {
      int idx = _computelists[cls]++;
      sl_assert(cls + 1 + idx < _computelists.size());
      _computelists[cls + 1 + idx] = l;
    }
  }
  // -> we tag all LUTs as being inserted already
  for (int l = 0; l < luts.size(); ++l) {
    _outputs[l] |= 4 | 8;
  }
}

// -----------------------------------------------------------------------------

void simulCycle_cpu(
  const vector<t_lut>&   luts,
  vector<t_bram>&       _brams,
  const vector<uchar>&   depths,
	const vector<int>&     step_starts,
	const vector<int>&     step_ends,
  const vector<int>&     fanout,
  const t_clock_state&   clock_state,
  vector<int>&          _computelists,
	vector<uchar>&        _outputs)
{
  // BRAMs
  simulBRAMS_cpu(_brams, depths, (int)step_starts.size(), fanout, clock_state, _computelists, _outputs);
  // process LUTs
  for (int depth = 0; depth < step_starts.size(); ++depth) {
    int cls = _computelists[depth];
    int num = _computelists[cls];
    // cerr << sprint("depth: %5d, num: %5d\n", depth, num);
    for (int n = 0; n < num ; ++n) {
      int l = _computelists[cls + 1 + n];
      simulLUT_cpu(l, luts, depths, (int)step_starts.size(), fanout, _computelists, _outputs);
    }
    // clear compute list for this depth
    _computelists[cls] = 0;
  }
}

// -----------------------------------------------------------------------------

void simulPosEdgeAll_cpu(
  const vector<t_lut>&  luts,
  vector<uchar>&       _outputs)
{
  for (int l = 0; l < luts.size(); ++l) {
    uchar d = _outputs[l] & 1;
    uchar q = (_outputs[l] >> 1) & 1;
    if (d != q) {
      if (d) {
        _outputs[l] |= 2;
      } else {
        _outputs[l] &= 0xfffffffd;
      }
    }
  }
}

// -----------------------------------------------------------------------------

// determines which clock domains fire at this posedge of the main clock
// (before any Q update, so on a q_domain D=1, Q=0 indicates a clock posedge)
static void simulClocks_cpu(
  const t_clocks&       clocks,
  const vector<uchar>&  outputs,
  t_clock_state&       _clock_state)
{
  _clock_state.fired[0] = 1; // main clock always fires
  for (int d = 1; d < (int)clocks.domains.size(); ++d) {
    const auto& c = clocks.domains[d];
    uchar level   = c.inverted ? 0 : 1;
    if (c.q_domain) {
      // check whether the source register will get to the active level
      uchar d_src =  outputs[c.src >> 1] & 1;
      uchar q_src = (outputs[c.src >> 1] >> 1) & 1;
      _clock_state.fired[d] =  _clock_state.fired[c.src_domain]
                            && d_src == level && q_src != level;
    } else {
      // check whether the source signal will get to the active level
      // prev tracks the previous status as the clock is combinational (!)
      uchar v = (outputs[c.src >> 1] >> (c.src & 1)) & 1;
      _clock_state.fired[d] = _clock_state.prev[d] == 1 - level && v == level;
      _clock_state.prev[d]  = v;
    }
  }
}

// -----------------------------------------------------------------------------

void simulPosEdge_cpu(
  const vector<t_lut>&  luts,
  const t_clocks&       clocks,
  const vector<uchar>&  depths,
  int                   numdepths,
  const vector<int>&    fanout,
  t_clock_state&       _clock_state,
  vector<int>&         _computelists,
  vector<uchar>&       _outputs)
{
  simulClocks_cpu(clocks, _outputs, _clock_state);
  int cls = _computelists[numdepths];
  // process LUTs
  int num  = _computelists[cls];
  int keep = 0;
  // cerr << sprint("posedge    num: %5d\n", num);
  for (int n = 0; n < num; ++n) {
    int l = _computelists[cls + 1 + n];
    if (!_clock_state.fired[luts[l].clock]) {
      // domain did not fire, remains in the list
      _computelists[cls + 1 + (keep++)] = l;
      continue;
    }
    uchar d = _outputs[l] & 1;
    uchar q = (_outputs[l] >> 1) & 1;
    if (d != q) {
      if (d) {
        _outputs[l] |= 2;
      } else {
        _outputs[l] &= 0xfffffffd;
      }
      // add fanout to compute list
      addFanout(l, 1, depths, numdepths, fanout, _computelists, _outputs);
    }
    // reset inserted flag
    _outputs[l] &= 7;
  }
  // keep only the LUTs of domains that did not fire
  _computelists[cls] = keep;
}

// -----------------------------------------------------------------------------

void simulPrintOutput_cpu(
  const vector<uchar>&             outputs,
  const vector<pair<string,int> >& outbits)
{
  // display result
  int val = 0;
  string str;
  for (int b = 0; b < outbits.size() ; b++) {
    int lut      = outbits[b].second >> 1;
    int q_else_d = outbits[b].second & 1;
    uchar bit = (outputs[lut] >> q_else_d) & 1;
    str = (bit ? "1" : "0") + str;
    val += bit << b;
  }
  fprintf(stderr,"b%s (d%03d h%03x)   \n",str.c_str(),val,val);
}

// -----------------------------------------------------------------------------

void simulSetSignal_cpu(
  int                      sig,
  bool                     v,
  const vector<uchar>&     depths,
  int                      numdepths,
  const vector<int>&       fanout,
  vector<int>&             _computelists,
  vector<uchar>&           _outputs
) {
  int  lut      = sig >> 1;
  int  q_else_d = sig & 1;
  // set D or Q
  if (v) {
    _outputs[lut] |=  (1 << q_else_d);
  } else {
    _outputs[lut] &= ~(1 << q_else_d);
  }
  // add fanout to compute list
  addFanout(lut, q_else_d, depths, numdepths, fanout, _computelists, _outputs);
}

// -----------------------------------------------------------------------------
