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

#pragma once

#include <vector>
#include <string>
#include <cstdint>
using namespace std;

#include "viewer_trace.h"

// LLM assisted <start>

// byte received by the screen
typedef struct {
  uint64_t time;   // time of the last bit
  uint8_t  byte;
  bool     dc;     // data (true) or command (false)
} t_spi_byte;

// SPI link of a screen, as driven by the Silice OLED drivers
typedef struct {
  string             prefix;   // pin names prefix, e.g. oled_
  int                clk = -1, mosi = -1, dc = -1, csn = -1, resn = -1; // var indices
  vector<t_spi_byte> bytes;
  vector<uint64_t>   resets;   // times at which resn goes low
  // decoder state, between calls of decodeSpi
  bool               started   = false;
  uint64_t           t_done    = 0;  // changes up to t_done are decoded
  int                rx_bits   = 0;  // bits of the byte being received
  uint8_t            rx_byte   = 0;
  bool               rx_dc     = false;
  uint64_t           prev_clk  = 0, prev_resn = 1;
} t_spi;

// finds the pins <prefix>clk, mosi, dc (and optional csn, resn) among the top ports
bool findSpiPins(const t_trace& trace, const string& prefix, t_spi& _spi);
// appends the bytes received by the screen since the last call: bits on the
// rising edges of clk while csn is low, MSB first, dc sampled on the first bit
// (SPI mode 0 and 3)
void decodeSpi(const t_trace& trace, t_spi& _spi);

// LLM assisted <end>
