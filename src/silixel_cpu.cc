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
// --------------------------------------------------------------

#include <LibSL.h>

#include <cstdlib>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iostream>
#include <limits>
#include <algorithm>
#include <string>
#include <sstream>

using namespace std;

#include "simul_cpu.h"
#include "blif.h"
#include "watch.h"
#include "silixel_silice.h"
#include "fstapi/fstapi.h"
#define FST_TS_S    0
#define FST_TS_MS  -3
#define FST_TS_US  -6
#define FST_TS_NS  -9
#define FST_TS_PS  -12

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
  w.group = w.scope.empty() ? w.label : w.scope + "." + w.label;
  w.bit_index = index(w.name);
  w.lut_index = I->second;
  w.fst_handle = 0;
  w.fst_type = FST_VT_VCD_WIRE;
  _watches.push_back(w);
  return _watches.back();
}

void setFstScope(fstWriterContext *fst, string scope)
{
  if (scope.empty()) return;
  vector<string> path;
  split(scope, '.', path);
  for (auto node : path) {
    fstWriterSetScope(fst, FST_ST_VCD_MODULE, node.c_str(), NULL);
  }
}

void unsetFstScope(fstWriterContext *fst, string scope)
{
  if (scope.empty()) return;
  vector<string> path;
  split(scope, '.', path);
  for (auto node : path) {
    fstWriterSetUpscope(fst);
  }
}

// -----------------------------------------------------------------------------

std::string lastId(std::string s)
{
  return s.substr(s.rfind('.') + 1);
}

// -----------------------------------------------------------------------------

const char *c_ClockAnim[] = {
"       _____  \n",
" _____/     \\  ",
"      _____   \n",
" ____/     \\_  ",
"     _____    \n",
" ___/     \\__  ",
"    _____     \n",
" __/     \\___  ",
"   _____      \n",
" _/     \\____  ",
"  _____       \n",
" /     \\_____  ",
" _____        \n",
"      \\_____/  ",
" ____       _ \n",
"     \\_____/   ",
" ___       __ \n",
"    \\_____/    ",
" __       ___ \n",
"   \\_____/     ",
" _       ____ \n",
"  \\_____/      ",
"        _____ \n",
" \\_____/       ",
};

void printUsage()
{
  fprintf(stderr,
    "usage: silixel_cpu --blif <file> [options]\n"
    "\n"
    "Simulates a blif netlist on the CPU and writes the trace to ./trace.fst\n"
    "\n"
    "options:\n"
    "  --blif <file>    blif netlist to simulate (required)\n"
    "  --cycles <n>     number of cycles to simulate, -1 for no limit (default: 10000)\n"
    "  --silice         Silice design: traces the variables and lines of the units\n"
    "                   using the Silice reports (*.vio.log, *.fsm.log) found next\n"
    "                   to the blif file\n"
    "  -h, --help       displays this help\n");
}

int main(int argc,const char **argv)
{
  bool silice_design = false;
  int num_cycles = 10000;
  const char *blif_path = "";

  fprintf(stderr, "<<<====----- Silixel v1.0 by @sylefeb -----====>>>\n");

  /// parse options
  int i = 1;
  while (i < argc) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      printUsage();
      exit(0);
    } else if (strcmp(argv[i], "--silice") == 0) {
      silice_design = true;
      ++i;
    } else if (strcmp(argv[i], "--cycles") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--cycles expects a parameter (integer, number of cycles to simulate)\n");
        exit(1);
      }
      ++i;
      num_cycles = atoi(argv[i]);
      ++i;
    } else if (strcmp(argv[i], "--blif") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--blif expects a parameter (string, file to load)\n");
        exit(1);
      }
      ++i;
      blif_path = argv[i];
      ++i;
    } else { ++i; }
  }

  if (blif_path[0] == 0) {
    fprintf(stderr, "no blif file on input (give one with --blif <filename>)\n\n");
    printUsage();
    exit(1);
  }

  /// checks
  {
    FILE *f = 0;
    fopen_s(&f, blif_path, "rb");
    if (f == NULL) {
      fprintf(stderr, "<error> cannot open input blif file %s\n", blif_path);
      exit(1);
    } else {
      fclose(f);
    }
  }

  /// check for the Silice reports on variables
  vector<string> silice_reports;
  if (silice_design) {
    listSiliceReports(blif_path, silice_reports);
  }

  /// load up design
  vector<t_lut>             luts;
  std::vector<t_bram>       brams;
  vector<pair<string,int> > outbits;
  vector<int>               ones;
  map<string, int>          indices;
  t_clocks                  clocks;
  readDesign(blif_path, luts, brams, outbits, ones, indices, clocks);

  vector<int>   step_starts;
  vector<int>   step_ends;
  vector<uchar> depths;
  analyze(luts, brams, outbits, indices, ones, clocks, step_starts, step_ends, depths);

  vector<int>   fanout;
  buildFanout(luts, fanout);

  /// add reset to init to ones
  bool has_reset = indices.count("reset") > 0;
  if (has_reset) {
    ones.push_back(indices.at("reset"));
  }

  /// simulate
  vector<uchar> outputs;
  vector<int>   computelists;
  t_clock_state clock_state;
  simulInit_cpu(luts, brams, clocks, step_starts, step_ends, ones, clock_state, computelists, outputs);

  /// automatically add all outputs as watches
  vector<t_watch> watches;
  vector<t_silice_unit> silice_units;
  if (silice_design) {
    // selection specialized to a silice design, using the Silice reports
    addSiliceDesign(blif_path, silice_reports, indices, clocks, silice_units, watches);
  } else {
    // selection for any other design
    for (auto signal : indices) {
      bool is_clock = false; // traced as a clock domain
      for (const auto& c : clocks.domains) {
        is_clock = is_clock || c.name == signal.first;
      }
      if (signal.first[0] != '$' && !is_clock) {
        auto &w = add_watch(signal.first, indices, watches);
        w.fst_type = FST_VT_VCD_WIRE;
      }
    }
  }
  if (has_reset) {
    add_watch("reset", indices, watches);
  }

  LibSL::CppHelpers::Console::clear();
  LibSL::CppHelpers::Console::pushCursor();
  fprintf(stderr, "       _____\n");
  fprintf(stderr, " init_/       ");
  // simulPrintOutput_cpu(outputs, outbits);

  // FST trace
  fstWriterContext *fst = fstWriterCreate("./trace.fst", 1);
  if (fst == NULL) {
    fprintf(stderr,"cannot open trace.fst for writing\n");
    exit(1);
  }
  fstWriterSetTimescale(fst, 1);
  fstWriterSetScope(fst, FST_ST_VCD_MODULE, "top", NULL);
  // -> clock domains, one variable per clock signal
  vector<fstHandle>        fst_domains(clocks.domains.size(), 0);
  map<string, fstHandle>   fst_clock_signals;
  fst_domains[0] = fstWriterCreateVar(fst, FST_VT_VCD_REG, FST_VD_IMPLICIT, 1, "clock", NULL);
  for (int d = 1; d < (int)clocks.domains.size(); ++d) {
    const string& name = clocks.domains[d].name;
    if (!fst_clock_signals.count(name)) {
      setFstScope(fst, scope_name(name));
      fst_clock_signals[name] = fstWriterCreateVar(fst, FST_VT_VCD_WIRE, FST_VD_IMPLICIT, 1, base_name(name).c_str(), NULL);
      unsetFstScope(fst, scope_name(name));
    }
    fst_domains[d] = fst_clock_signals[name];
  }
  // -> copies of the clocks, as aliases
  auto addClockAlias = [&](string scope, string label, int domain) {
    setFstScope(fst, scope);
    fstWriterCreateVar(fst, FST_VT_VCD_WIRE, FST_VD_IMPLICIT, 1, label.c_str(), fst_domains[domain]);
    unsetFstScope(fst, scope);
  };
  if (silice_design) {
    addSiliceFstClocks(fst, silice_units, fst_domains);
  } else {
    // (copies of the main clock, the others are simulated and watched)
    for (auto& a : clocks.aliases) {
      if (indices.count(a.first) || a.first == clocks.domains[0].name) continue;
      int    bit   = index(a.first);
      string label = base_name(a.first) + (bit < 0 ? "" : "[" + to_string(bit) + "]");
      addClockAlias(scope_name(a.first), label, a.second);
    }
  }
  // -> group individual bits
  map<string, int> bitcounts;
  for (auto &w : watches) {
    bitcounts[w.group] = max(bitcounts[w.group], w.bit_index+1);
  }
  set<string> added;
  for (auto& w : watches) {
    if (!added.count(w.group)) {
      added.insert(w.group);
      setFstScope(fst, w.scope);
      w.fst_handle = fstWriterCreateVar(fst, FST_VT_VCD_REG, FST_VD_IMPLICIT, max(1,bitcounts[w.group]), w.label.c_str(), NULL);
      unsetFstScope(fst, w.scope);
    }
  }
  // -> source file of the units with a traced FSM, source line of each traced FSM
  if (silice_design) {
    addSiliceFstSources(fst, silice_units);
  }

  LibSL::CppHelpers::Console::popCursor();
  LibSL::CppHelpers::Console::pushCursor();

  int anim = 0;
  Every ev(100);

  // settle the combinational logic
  simulCycle_cpu(luts, brams, depths, step_starts, step_ends, fanout, clock_state, computelists, outputs);

  int cycles = 0;
  while (num_cycles == -1 || cycles < num_cycles) {

    fstWriterEmitTimeChange(fst, (cycles << 1) + 0);
    fstWriterEmitValueChange(fst, fst_domains[0], "0");

    // posedge, then settle so that traced values are consistent
    fstWriterEmitTimeChange(fst, (cycles << 1) + 1);
    fstWriterEmitValueChange(fst, fst_domains[0], "1");
    simulPosEdge_cpu(luts, clocks, depths, (int)step_starts.size(), fanout, clock_state, computelists, outputs);
    // reset is high for the first 16 posedges (forced after the posedge
    // as a register reset would otherwise be overwritten by its D)
    if (has_reset && cycles < 16) {
      simulSetSignal_cpu(indices.at("reset"), cycles < 15, depths, (int)step_starts.size(), fanout, computelists, outputs);
    }
    simulCycle_cpu(luts, brams, depths, step_starts, step_ends, fanout, clock_state, computelists, outputs);
    for (auto& s : fst_clock_signals) {
      int src = indices.at(s.first);
      fstWriterEmitValueChange(fst, s.second, ((outputs[src >> 1] >> (src & 1)) & 1) ? "1" : "0");
    }

    int console_out = ev.expired() || (cycles == num_cycles-1);

    if (console_out) {
      LibSL::CppHelpers::Console::popCursor();
      LibSL::CppHelpers::Console::pushCursor();
      int a = anim % 12;
      fprintf(stderr, c_ClockAnim[a * 2 + 0]);
      fprintf(stderr, c_ClockAnim[a * 2 + 1]);
      ++anim;
      if (num_cycles > -1) {
        fprintf(stderr, " (%7d cycles, %3d%% completed)\n", cycles, 100 * cycles / num_cycles);
      } else {
        fprintf(stderr, "\n");
      }
    }

    // print and trace watches
    map<string, string> values;
    for (auto w : watches) {
      int b        = w.lut_index;
      int lut      = b >> 1;
      int q_else_d = b & 1;
      int bit      = (outputs[lut] >> q_else_d) & 1;
      if (w.bit_index > -1) {
        if (values[w.group].empty()) {
          values[w.group].resize(bitcounts[w.group], '0');
        }
        values[w.group][bitcounts[w.group]-1-w.bit_index] = bit ? '1' : '0';
      } else {
        values[w.group] = bit ? "1" : "0";
      }
    }
    set<string> added;
    const int max_display = 16;
    int num_display = 0;
    for (auto w : watches) {
      if (!added.count(w.group)) {
        added.insert(w.group);
        fstWriterEmitValueChange(fst, w.fst_handle, values[w.group].c_str());
        if (console_out && !silice_design && num_display < max_display) {
          fprintf(stderr, "%-40s %s (%s)\n", w.base_name.c_str(), values[w.group].c_str(),w.name.c_str());
          ++num_display;
        }
      }
    }
    // trace the source file of the units, and the source line of each FSM
    if (silice_design) {
      traceSiliceSources(fst, silice_units, values, cycles == 0);
    }
    if (console_out && silice_design) {
      // display all variables, outputs and inputs of all units
      printSiliceUnits(silice_units, values);
      if (has_reset) {
        fprintf(stderr, "%-47s %s\n", "reset", values["reset"].c_str());
      }
    }

    ++cycles;
    // Sleep(500); /// slow down on purpose
  }

  fstWriterClose(fst);

  fprintf(stderr, "\n\noutput: trace.fst\n\n");

	return 0;
}

// -----------------------------------------------------------------------------
