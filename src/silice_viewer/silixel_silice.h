// @sylefeb, Silice specific support for silixel_silice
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

#include "../session.h"

// LLM assisted <start>

// helpers defined in session.cc
// renames a top-level scope of the netlist in the trace
void   renameFstRoot(string node, string name);
// scope of the netlist as written in the trace
string fstScope(string scope);
// enters/leaves a scope of the netlist in the trace
void   setScope(Tracer *tr, string scope);
void   unsetScope(Tracer *tr, string scope);

// Silice vio, from .vio.log report
typedef struct {
  string         name;     // true (source) name
  string         internal; // internal name (unique within the unit)
  string         kind;     // var / output / input
  string         usage;    // ff / wire / const / bound / notused / ...
  vector<string> vnames;   // low-level signal names (d,q for FFs)
  string         port;     // output FFs: comb (port is d) / reg (port is q), empty otherwise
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
  Tracer::TracerHandle *sig_line = nullptr; // traced source line
  string             line_label;   // display name of the traced source line
} t_silice_fsm;

// Silice unit, from .vio.log report
typedef struct s_silice_unit {
  string               name;   // from the report (e.g. M_main_divA, main for the root)
  string               module; // Verilog module name (e.g. M_main_divA, M_main for main)
  bool                 root = false; // root unit of the report
  string               report; // file name of the report where found
  string               scope;  // hierarchical scope
  vector<t_silice_var> vars;
  vector<t_silice_fsm> fsms;   // FSMs (from the .fsm.log reports)
  string               file;   // source file of the unit (from the .fsm.log reports)
  Tracer::TracerHandle *sig_file = nullptr; // traced source file
  string               file_label; // display name of the traced source file
  string               clock;  // display name of the clock, empty if not in netlist
  string               reset;  // display name of the reset, empty if not in netlist
  string               reset_group; // watch group of the reset
} t_silice_unit;

// finds the Silice .vio.log reports in the directory of the blif file, false if none
bool findSiliceReports(string blif_path, vector<string>& _paths);
// lists the Silice .vio.log reports in the directory of the blif file, exits if none
void listSiliceReports(string blif_path, vector<string>& _paths);
// loads the Silice reports and adds watches for the units found in the netlist
void addSiliceDesign(string blif_path, const vector<string>& reports, const map<string, int>& indices,
  vector<t_silice_unit>& _units, vector<t_watch>& _watches);
// declares in the trace the source file of the units with a traced FSM,
// and the source line of each traced FSM
void addSiliceSources(Tracer *tracer, vector<t_silice_unit>& _units);
// traces the source file of the units, and the source line of each FSM
void traceSiliceSources(Tracer *tracer, vector<t_silice_unit>& _units, map<string, string>& values, bool first);
// displays all variables, outputs and inputs of all units
void printSiliceUnits(const vector<t_silice_unit>& units, map<string, string>& values);
// Silice description of the trace (units, roles of the signals, source files)
// fst_root is the FST scope above the units
string siliceInfo(string blif_path, string fst_root, const vector<t_silice_unit>& units);

// session tracing the units, variables and source lines of a Silice design,
// using the Silice reports found next to the blif file (exits if none)
class SiliceSession : public Session
{
public:
  using Session::Session;
  // helpers used when selecting the watches
  using Session::scope_name;
  using Session::index;
  using Session::add_watch;
  // Silice description of the trace
  string siliceInfo() const;
protected:
  void   selectWatches() override;
  void   traceSetup() override;
  void   traceStep() override;
private:
  vector<t_silice_unit> m_Units;
};

// LLM assisted <end>
