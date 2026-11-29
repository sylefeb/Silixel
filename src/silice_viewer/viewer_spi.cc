// @sylefeb, SPI link of screens for silixel_silice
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

#include <algorithm>

#include "viewer_spi.h"
#include "viewer_periph.h"

// LLM assisted <start>

bool findSpiPins(const t_trace& trace, const string& prefix, t_spi& _spi)
{
  _spi        = t_spi();
  _spi.prefix = prefix;
  _spi.clk    = findTopPort(trace, {prefix + "clk"},  1);
  _spi.mosi   = findTopPort(trace, {prefix + "mosi"}, 1);
  _spi.dc     = findTopPort(trace, {prefix + "dc"},   1);
  _spi.csn    = findTopPort(trace, {prefix + "csn"},  1);
  _spi.resn   = findTopPort(trace, {prefix + "resn"}, 1);
  return _spi.clk >= 0 && _spi.mosi >= 0 && _spi.dc >= 0;
}

void decodeSpi(const t_trace& trace, t_spi& _spi)
{
  auto changes = [&](int var) -> const t_changes* {
    return var >= 0 ? &trace.changes[trace.vars[var].handle] : NULL;
  };
  // changes after t_done (all of them on the first call)
  uint64_t t_from = _spi.started ? _spi.t_done + 1 : 0;
  /// times at which the link state may change: changes of clk, csn and resn
  vector<uint64_t> times;
  for (int var : {_spi.clk, _spi.csn, _spi.resn}) {
    if (const t_changes *c = changes(var)) times.insert(times.end(), c->times.begin() + changeFrom(*c, t_from), c->times.end());
  }
  sort(times.begin(), times.end());
  times.erase(unique(times.begin(), times.end()), times.end());
  /// bits, as in the screen of the Silice verilator framework
  // without csn the screen is selected, without resn it is never in reset
  Sampler  s_clk(changes(_spi.clk)), s_mosi(changes(_spi.mosi)), s_dc(changes(_spi.dc));
  Sampler  s_csn(changes(_spi.csn), 0), s_resn(changes(_spi.resn), 1);
  if (_spi.started) {
    for (Sampler *s : {&s_clk, &s_mosi, &s_dc, &s_csn, &s_resn}) s->seek(_spi.t_done);
  }
  for (uint64_t t : times) {
    uint64_t clk  = s_clk.at(t) & 1;
    uint64_t resn = s_resn.at(t) & 1;
    if (!resn && _spi.prev_resn) _spi.resets.push_back(t);
    _spi.prev_resn = resn;
    if (!resn) {
      _spi.rx_bits = 0;
    } else if ((s_csn.at(t) & 1) == 0 && clk && !_spi.prev_clk) {
      if (_spi.rx_bits == 0) {
        _spi.rx_dc   = (s_dc.at(t) & 1) != 0;
        _spi.rx_byte = 0;
      }
      _spi.rx_byte |= (uint8_t)((s_mosi.at(t) & 1) << (7 - _spi.rx_bits));
      _spi.rx_bits  = (_spi.rx_bits + 1) & 7;
      if (_spi.rx_bits == 0) _spi.bytes.push_back(t_spi_byte{t, _spi.rx_byte, _spi.rx_dc});
    }
    _spi.prev_clk = clk;
  }
  _spi.started = true;
  _spi.t_done  = max(_spi.t_done, trace.t_end);
}

// LLM assisted <end>
