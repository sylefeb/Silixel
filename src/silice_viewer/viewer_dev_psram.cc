// @sylefeb, QSPI PSRAM simulated with the design, for silixel_silice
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

#include <cstdio>
#include <cstdlib>

#include "viewer_dev_spimem.h"

// LLM assisted <start>

// QSPI PSRAM (APS6404 like)
class QPsram : public SpiMem
{
public:
  QPsram() : SpiMem("PSRAM", "ram_", 8 << 20) {}
protected:
  bool    command(uint8_t cmd, t_spimem_cmd& _spec) override;
  uint8_t regByte(uint8_t cmd, int i) override;
};

bool QPsram::command(uint8_t cmd, t_spimem_cmd& _s)
{
  switch (cmd) {
  case 0x35: _s.label = "enter QPI";  _s.qpi = 1; return true;
  case 0xF5: _s.label = "exit QPI";   _s.qpi = 0; return true;
  case 0x03: _s.label = "read";       _s.addr_bits = 24; _s.data = e_DataRead; return true;
  case 0x0B: _s.label = "fast read";  _s.addr_bits = 24; _s.dummy_clocks = m_Qpi ? 4 : 8;
             _s.data = e_DataRead; return true;
  case 0xEB: _s.label = "quad read";  _s.addr_bits = 24; _s.addr_lines = 4; _s.dummy_clocks = 6;
             _s.data_lines = 4; _s.data = e_DataRead; return true;
  case 0x02: _s.label = "write";      _s.addr_bits = 24; _s.data = e_DataWrite; return true;
  case 0x38: _s.label = "quad write"; _s.addr_bits = 24; _s.addr_lines = 4;
             _s.data_lines = 4; _s.data = e_DataWrite; return true;
  case 0x66: _s.label = "reset enable"; return true;
  case 0x99: _s.label = "reset";      _s.reset = true; return true;
  case 0x9F: _s.label = "read id";    _s.addr_bits = 24; _s.data = e_DataReg; return true;
  default:   return false;
  }
}

uint8_t QPsram::regByte(uint8_t /*cmd*/, int i)
{
  static const uint8_t id[2] = {0x0D, 0x5D};
  return i < 2 ? id[i] : 0x00;
}

void createPsram(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  QPsram *p = new QPsram();
  string err;
  if (!opts.psram.empty() && !p->load(opts.psram, err)) {
    fprintf(stderr, "<error> --psram: %s\n", err.c_str());
    exit(1);
  }
  _created.push_back(unique_ptr<SimDevice>(p));
}

// LLM assisted <end>
