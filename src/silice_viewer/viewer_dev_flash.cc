// @sylefeb, SPI flash simulated with the design, for silixel_silice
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

// SPI flash (W25Q128 like), read-only: writes and erases are ignored
class SpiFlash : public SpiMem
{
public:
  SpiFlash() : SpiMem("flash", "sf_", 16 << 20) {}
protected:
  bool    command(uint8_t cmd, t_spimem_cmd& _spec) override;
  uint8_t regByte(uint8_t cmd, int i) override;
};

bool SpiFlash::command(uint8_t cmd, t_spimem_cmd& _s)
{
  switch (cmd) {
  case 0x03: _s.label = "read";            _s.addr_bits = 24; _s.data = e_DataRead; return true;
  case 0x0B: _s.label = "fast read";       _s.addr_bits = 24; _s.dummy_clocks = 8; _s.data = e_DataRead; return true;
  case 0x6B: _s.label = "quad output read"; _s.addr_bits = 24; _s.dummy_clocks = 8;
             _s.data_lines = 4; _s.data = e_DataRead; return true;
  case 0x3B: _s.label = "dual output read"; _s.addr_bits = 24; _s.dummy_clocks = 8;
             _s.data_lines = 2; _s.data = e_DataRead; return true;
  case 0xBB: _s.label = "dual I/O read";   _s.addr_bits = 24; _s.addr_lines = 2; _s.mode_clocks = 4;
             _s.data_lines = 2; _s.data = e_DataRead; _s.continuous = true; return true;
  case 0xEB: _s.label = "quad I/O read";   _s.addr_bits = 24; _s.addr_lines = 4; _s.mode_clocks = 2;
             _s.dummy_clocks = 4; _s.data_lines = 4; _s.data = e_DataRead; _s.continuous = true; return true;
  case 0xAB: _s.label = "wake-up"; return true;
  case 0x9F: _s.label = "JEDEC id";        _s.data = e_DataReg; return true;
  case 0x05: _s.label = "read status";     _s.data = e_DataReg; return true;
  case 0x66: _s.label = "reset enable"; return true;
  case 0x99: _s.label = "reset";           _s.reset = true; return true;
  case 0x06: _s.label = "write enable (ignored)"; return true;
  case 0x04: _s.label = "write disable (ignored)"; return true;
  case 0x02: _s.label = "page program (ignored)"; _s.addr_bits = 24; return true;
  case 0x20: _s.label = "sector erase (ignored)"; _s.addr_bits = 24; return true;
  case 0xD8: _s.label = "block erase (ignored)";  _s.addr_bits = 24; return true;
  default:   return false;
  }
}

uint8_t SpiFlash::regByte(uint8_t cmd, int i)
{
  static const uint8_t id[3] = {0xEF, 0x40, 0x18};
  return cmd == 0x9F ? id[i % 3] : 0x00;
}

void createFlash(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  SpiFlash *f = new SpiFlash();
  string err;
  if (!opts.flash.empty() && !f->load(opts.flash, err)) {
    fprintf(stderr, "<error> --flash: %s\n", err.c_str());
    exit(1);
  }
  _created.push_back(unique_ptr<SimDevice>(f));
}

// LLM assisted <end>
