// @sylefeb, Silice specific support for silixel_cpu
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
#include <map>
using namespace std;

#include "read.h"
#include "watch.h"

// LLM assisted <start>

// Silice vio, from .vio.log report
typedef struct {
  string         name;     // true (source) name
  string         internal; // internal name (unique within the unit)
  string         kind;     // var / output / input
  string         usage;    // ff / wire / const / bound / notused / ...
  vector<string> vnames;   // low-level signal names (d,q for FFs)
  string         label;    // display name
  string         group;    // watch group, empty if not in netlist
} t_silice_var;

// Silice FSM of a unit, from .fsm.log report
typedef struct s_silice_fsm {
  int                id;     // FSM index (N in _q__idx_fsmN)
  string             label;  // display name (stateN)
  string             group;  // watch group of the state register, empty if not in netlist
  map<uint64_t, int> lines;  // state value => first (min) source line of the state
  int                line     = 0; // current source line (traced as lineN)
  fstHandle          fst_line = 0;
} t_silice_fsm;

// Silice unit, from .vio.log report
typedef struct s_silice_unit {
  string               name;   // from the report (e.g. M_main_divA, __main for the root)
  string               module; // Verilog module name (e.g. M_main_divA, M_main for a __main)
  string               report; // file name of the report where found
  string               scope;  // hierarchical scope
  vector<t_silice_var> vars;
  vector<t_silice_fsm> fsms;   // FSMs (from the .fsm.log reports)
  string               file;   // source file of the unit (from the .fsm.log reports)
  fstHandle            fst_file = 0;
  string               clock;  // display name of the clock, empty if not a clock signal
  int                  clock_domain = -1;
  string               reset;  // display name of the reset, empty if not in netlist
  string               reset_group; // watch group of the reset
} t_silice_unit;

// lists the Silice .vio.log reports in the directory of the blif file
void listSiliceReports(string blif_path, vector<string>& _paths);
// loads the Silice reports and adds watches for the units found in the netlist
void addSiliceDesign(string blif_path, const vector<string>& reports, const map<string, int>& indices,
  const t_clocks& clocks, vector<t_silice_unit>& _units, vector<t_watch>& _watches);
// declares the clock of each unit in the FST trace, as an alias of its domain
void addSiliceFstClocks(fstWriterContext *fst, const vector<t_silice_unit>& units, const vector<fstHandle>& fst_domains);
// declares in the FST trace the source file of the units with a traced FSM,
// and the source line of each traced FSM
void addSiliceFstSources(fstWriterContext *fst, vector<t_silice_unit>& _units);
// traces the source file of the units, and the source line of each FSM
void traceSiliceSources(fstWriterContext *fst, vector<t_silice_unit>& _units, map<string, string>& values, bool first);
// displays all variables, outputs and inputs of all units
void printSiliceUnits(const vector<t_silice_unit>& units, map<string, string>& values);

// LLM assisted <end>
