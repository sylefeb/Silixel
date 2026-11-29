// @sylefeb, peripherals of silixel_silice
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
#include <cstdlib>

#include "viewer_periph.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

static const t_periph_kind c_Kinds[] = {
  { "vga",  detectVGA  },
  { "hdmi", detectHDMI },
  { "oled", detectOLED },
};

void detectPeripherals(const t_trace& trace, const t_periph_options& opts, vector<unique_ptr<Peripheral> >& _found)
{
  for (const t_periph_kind& k : c_Kinds) {
    k.detect(trace, opts, _found);
  }
}

static const t_simdev_kind c_DevKinds[] = {
  { "flash", createFlash },
  { "psram", createPsram },
  { "uart",  createUart  },
  { "sdcard", createSdcard },
#ifdef SILIXEL_SDRAM
  { "sdram", createSdram },
#endif
};

bool parseLoadSpec(const string& spec, string& _path, size_t& _offset, string& _err)
{
  _path   = spec;
  _offset = 0;
  size_t at = spec.rfind('@');
  if (at == string::npos) return true;
  _path = spec.substr(0, at);
  char *end = NULL;
  _offset = (size_t)strtoull(spec.c_str() + at + 1, &end, 0);
  if (end == NULL || *end != '\0') {
    _err = "invalid offset in '" + spec + "'";
    return false;
  }
  return true;
}

void createSimDevices(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  for (const t_simdev_kind& k : c_DevKinds) {
    k.create(opts, _created);
  }
}

// -----------------------------------------------------------------------------

static bool matches(const t_trace& trace, const t_var& v, int width)
{
  return trace.changes[v.handle].narrow && (width <= 0 || v.width == width);
}

int findTopPort(const t_trace& trace, const vector<string>& names, int width)
{
  if (trace.top < 0) return findVar(trace, names, width);
  int best = -1, best_rank = 0;
  for (int i : trace.scopes[trace.top].vars) {
    const t_var& v = trace.vars[i];
    if (v.role != e_Input && v.role != e_Output) continue;
    if (!matches(trace, v, width)) continue;
    auto N = find(names.begin(), names.end(), v.name);
    if (N == names.end()) continue;
    int rank = (int)(N - names.begin());
    if (best < 0 || rank < best_rank) { best = i; best_rank = rank; }
  }
  return best;
}

int findVar(const t_trace& trace, const vector<string>& names, int width)
{
  int best = -1, best_rank = 0;
  for (int i = 0; i < (int)trace.vars.size(); ++i) {
    const t_var& v = trace.vars[i];
    if (!matches(trace, v, width)) continue;
    auto N = find(names.begin(), names.end(), v.name);
    if (N == names.end()) continue;
    int rank = trace.scopes[v.scope].depth * 100 + (int)(N - names.begin());
    if (best < 0 || rank < best_rank) { best = i; best_rank = rank; }
  }
  return best;
}

int findSignal(const t_trace& trace, const vector<string>& names, int width)
{
  int v = findTopPort(trace, names, width);
  return v >= 0 ? v : findVar(trace, names, width);
}

// LLM assisted <end>
