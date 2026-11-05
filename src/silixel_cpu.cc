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
#include "fstapi/fstapi.h"
#define FST_TS_S    0
#define FST_TS_MS  -3
#define FST_TS_US  -6
#define FST_TS_NS  -9
#define FST_TS_PS  -12

// -----------------------------------------------------------------------------

typedef struct {
  string     name;
  string     base_name;
  string     scope;     // hierarchical scope (dot separated)
  string     group;     // key grouping of the bits of a variable
  string     label;     // variable display name
  int        bit_index;
  int        lut_index;
  fstHandle  fst_handle;
  fstVarType fst_type;
} t_watch;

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
typedef struct {
  int                id;     // FSM index (N in _q__idx_fsmN)
  string             label;  // display name (stateN)
  string             group;  // watch group of the state register, empty if not in netlist
  map<uint64_t, int> lines;  // state value => first (min) source line of the state
  int                line     = 0; // current source line (traced as lineN)
  fstHandle          fst_line = 0;
} t_silice_fsm;

// Silice unit, from .vio.log report
typedef struct {
  string               name;   // from the report (e.g. M_main_divA, __main for the root)
  string               module; // Verilog module name (e.g. M_main_divA, M_main for a __main)
  string               report; // file name of the report where found
  string               scope;  // hierarchical scope
  vector<t_silice_var> vars;
  vector<t_silice_fsm> fsms;   // FSMs (from the .fsm.log reports)
  string               file;   // source file of the unit (from the .fsm.log reports)
  fstHandle            fst_file = 0;
} t_silice_unit;

// Silice FSM report of a unit, from <source>.fsm.log
typedef struct {
  string                        file;  // source file (e.g. main.si)
  map<int, map<uint64_t, int> > fsms;  // FSM index => state value => first source line
} t_silice_fsm_log;

// Silice .vio.log report
typedef struct {
  string                path;
  string                file;  // file name (e.g. cpu_blinky.v.vio.log)
  string                basename;  // file name before the extensions (e.g. cpu_blinky)
  vector<t_silice_unit> units;
} t_silice_report;

string fileName(string path)
{
  size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

string fileDir(string path)
{
  size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? "./" : path.substr(0, slash + 1);
}

string filebasename(string path)
{
  string file = fileName(path);
  return file.substr(0, file.find('.'));
}

string joinPath(const vector<string>& path, int from, int to, string sep)
{
  string str;
  for (int i = from; i < to; ++i) {
    str += (i > from ? sep : "") + path[i];
  }
  return str;
}

// lists the Silice .vio.log reports in the directory of the blif file
void listSiliceReports(string blif_path, vector<string>& _paths)
{
  string dir = fileDir(blif_path);
  vector<string> files;
  try {
    LibSL::System::File::listFiles(dir.c_str(), files);
  } catch (...) {
    fprintf(stderr, "<error> cannot list directory '%s' to find Silice reports\n", dir.c_str());
    exit(1);
  }
  sort(files.begin(), files.end());
  const string ext = ".vio.log";
  for (auto& f : files) {
    if (f.size() > ext.size() && f.compare(f.size() - ext.size(), ext.size(), ext) == 0) {
      _paths.push_back(dir + f);
    }
  }
  if (_paths.empty()) {
    fprintf(stderr, "<error> no Silice report (*.vio.log) found in '%s'\n", dir.c_str());
    fprintf(stderr, "        (in --silice mode they are expected next to the blif file)\n");
    exit(1);
  }
}

void readSiliceReport(string path, t_silice_report& _report)
{
  _report.path = path;
  _report.file = fileName(path);
  _report.basename = filebasename(path);
  ifstream f(path);
  if (!f) {
    fprintf(stderr, "<error> cannot open Silice report '%s'\n", path.c_str());
    exit(1);
  }
  string line;
  int    line_num = 0;
  while (getline(f, line)) {
    ++line_num;
    istringstream hdr(line);
    t_silice_unit unit;
    unit.report = _report.file;
    int num = -1;
    if (!(hdr >> unit.name)) continue; // empty line
    if (!(hdr >> num) || num < 0) {
      fprintf(stderr, "<error> Silice report '%s', line %d: expected a unit name and a number of variables\n", path.c_str(), line_num);
      exit(1);
    }
    map<string, int> name_count;
    for (int v = 0; v < num; ++v) {
      if (!getline(f, line)) {
        fprintf(stderr, "<error> Silice report '%s': unexpected end of file in unit '%s'\n", path.c_str(), unit.name.c_str());
        exit(1);
      }
      ++line_num;
      istringstream ls(line);
      t_silice_var var;
      string decl_line, vnames;
      if (!(ls >> var.name >> var.internal >> decl_line >> var.kind >> var.usage)) {
        fprintf(stderr, "<error> Silice report '%s', line %d: malformed variable description\n", path.c_str(), line_num);
        exit(1);
      }
      if ((ls >> vnames) && vnames != "#") {
        split(vnames, ',', var.vnames);
      }
      ++name_count[var.name];
      unit.vars.push_back(var);
    }
    // true names may be shared (e.g. members of a memory), use internal names then
    for (auto& var : unit.vars) {
      var.label = name_count[var.name] > 1 ? var.internal : var.name;
    }
    unit.module = unit.name;
    _report.units.push_back(unit);
  }
  // Verilog module name of the root unit (__main), from the .alg.log report:
  // the module listed there that is not one of the other units of the report
  string root_module;
  string alg_path = path.substr(0, path.size() - string(".vio.log").size()) + ".alg.log";
  ifstream alg(alg_path);
  if (alg) {
    vector<string> remaining;
    while (getline(alg, line)) {
      istringstream ls(line);
      string module;
      if (!(ls >> module)) continue;
      bool known = false;
      for (auto& unit : _report.units) {
        known = known || (unit.name == module);
      }
      if (!known) remaining.push_back(module);
    }
    if (remaining.size() == 1) {
      root_module = remaining.front();
    }
  }
  if (root_module.empty()) {
    root_module = "M_" + _report.basename; // best guess
  }
  for (auto& unit : _report.units) {
    if (unit.name == "__main") unit.module = root_module;
  }
}

// A report describes a root unit (__main) and the units instantiated below it,
// named M_<root unit>_<instance path joined by '_'>. This returns the candidate
// (root unit, root scope) pairs for a unit given the scopes of the netlist.
void siliceUnitCandidates(string unit, const set<string>& scopes, set<pair<string, string> >& _cands)
{
  if (unit.compare(0, 2, "M_") != 0) return;
  for (auto& s : scopes) {
    vector<string> path;
    split(s, '.', path);
    string rel;
    for (int k = (int)path.size() - 1; k > 0; --k) {
      rel = "_" + path[k] + rel;
      if (unit.size() > 2 + rel.size() && unit.compare(unit.size() - rel.size(), rel.size(), rel) == 0) {
        _cands.insert(make_pair(unit.substr(2, unit.size() - 2 - rel.size()), joinPath(path, 0, k, ".")));
      }
    }
  }
}

// number of variables of a unit found in the netlist under a scope
int siliceFoundVars(const t_silice_unit& unit, string scope, const map<string, int>& indices)
{
  int num = 0;
  for (auto& var : unit.vars) {
    for (auto& vn : var.vnames) {
      string full = scope + "." + vn;
      auto I = indices.lower_bound(full);
      if (I != indices.end() && (I->first == full || I->first.compare(0, full.size() + 1, full + "[") == 0)) {
        ++num;
        break;
      }
    }
  }
  return num;
}

// locates the units of a report in the netlist, adding one unit per instance
void locateSiliceReport(const t_silice_report& report, bool is_top, const set<string>& scopes,
  const map<string, int>& indices, vector<t_silice_unit>& _units)
{
  // (root unit, root scope) pairs consistent across all units below the root
  set<pair<string, string> > cands;
  bool has_sub_units = false;
  for (auto& unit : report.units) {
    if (unit.name == "__main") continue;
    set<pair<string, string> > c;
    siliceUnitCandidates(unit.name, scopes, c);
    if (has_sub_units) {
      set<pair<string, string> > common;
      set_intersection(cands.begin(), cands.end(), c.begin(), c.end(), inserter(common, common.begin()));
      cands = common;
    } else {
      cands = c;
    }
    has_sub_units = true;
  }
  string      root_unit;
  set<string> roots;
  if (has_sub_units) {
    set<string> root_units;
    for (auto& c : cands) root_units.insert(c.first);
    if (root_units.size() == 1) {
      root_unit = *root_units.begin();
    } else if (root_units.count(report.basename)) {
      root_unit = report.basename;
    } else if (is_top && root_units.size() > 1) {
      for (auto& c : cands) {
        if (c.second == "__main") { root_unit = c.first; break; }
      }
    }
    for (auto& c : cands) {
      if (c.first == root_unit) roots.insert(c.second);
    }
  } else if (is_top) {
    if (scopes.count("__main")) roots.insert("__main");
  } else {
    // only a root unit: locate its instances by the variables found in the netlist
    int best = 0;
    for (auto& unit : report.units) {
      for (auto& s : scopes) {
        if (s == "__main") continue; // the top report root
        int num = siliceFoundVars(unit, s, indices);
        if (num > best) {
          best = num; roots.clear();
        }
        if (num == best && num > 0) {
          roots.insert(s);
        }
      }
    }
  }
  if (roots.empty()) {
    fprintf(stderr, "<warning> cannot locate the units of Silice report '%s' in the netlist\n", report.file.c_str());
    for (auto& unit : report.units) {
      _units.push_back(unit);
    }
    return;
  }
  // one unit per instance of the root
  for (auto& root : roots) {
    for (auto& unit : report.units) {
      t_silice_unit u = unit;
      if (unit.name == "__main") {
        u.scope = root;
      } else {
        string prefix = root + ".";
        for (auto I = scopes.lower_bound(prefix); I != scopes.end()
          && I->compare(0, prefix.size(), prefix) == 0; ++I) {
          vector<string> path;
          split(I->substr(prefix.size()), '.', path);
          if (unit.name == "M_" + root_unit + "_" + joinPath(path, 0, (int)path.size(), "_")) {
            u.scope = *I;
            break;
          }
        }
      }
      _units.push_back(u);
    }
  }
}

// loads all Silice reports and locates their units in the netlist
void loadSiliceReports(string blif_path, const vector<string>& paths, const map<string, int>& indices, vector<t_silice_unit>& _units)
{
  // gather all scopes of the netlist
  set<string> scopes;
  for (auto& signal : indices) {
    string s = scope_name(signal.first);
    while (!s.empty() && !scopes.count(s)) {
      scopes.insert(s);
      s = scope_name(s);
    }
  }
  for (auto& path : paths) {
    t_silice_report report;
    readSiliceReport(path, report);
    // the top report is the one of the Verilog the blif was produced from
    bool is_top = report.basename == filebasename(blif_path) || paths.size() == 1;
    locateSiliceReport(report, is_top, scopes, indices, _units);
  }
  // order by hierarchy, units not found last
  stable_sort(_units.begin(), _units.end(), [](const t_silice_unit& a, const t_silice_unit& b) {
    if (a.scope.empty() || b.scope.empty()) return !a.scope.empty() && b.scope.empty();
    return a.scope < b.scope;
  });
}

// finds the netlist signals of a variable: either a single bit, or its bits (name[i])
void findSignalBits(string full, const map<string, int>& indices, vector<string>& _found)
{
  if (indices.count(full)) {
    _found.push_back(full);
  }
  string prefix = full + "[";
  for (auto I = indices.lower_bound(prefix); I != indices.end()
    && I->first.compare(0, prefix.size(), prefix) == 0; ++I) {
    _found.push_back(I->first);
  }
}

// loads the Silice FSM reports (<source>.fsm.log), next to the blif file
// each line is: <unit module> fsm<N> <state value> <source lines of the state>
void loadSiliceFsmLogs(string blif_path, map<string, t_silice_fsm_log>& _logs)
{
  string dir = fileDir(blif_path);
  vector<string> files;
  try {
    LibSL::System::File::listFiles(dir.c_str(), files);
  } catch (...) {
    return;
  }
  sort(files.begin(), files.end());
  const string ext = ".fsm.log";
  for (auto& f : files) {
    if (f.size() <= ext.size() || f.compare(f.size() - ext.size(), ext.size(), ext) != 0) continue;
    string source = f.substr(0, f.size() - ext.size());
    ifstream in(dir + f);
    if (!in) {
      fprintf(stderr, "<warning> cannot open Silice FSM report '%s'\n", (dir + f).c_str());
      continue;
    }
    string line;
    int    line_num = 0;
    while (getline(in, line)) {
      ++line_num;
      istringstream ls(line);
      string module, fsm;
      string state;
      if (!(ls >> module)) continue; // empty line
      if (!(ls >> fsm >> state) || fsm.compare(0, 3, "fsm") != 0 || fsm.size() < 4) {
        fprintf(stderr, "<warning> Silice FSM report '%s', line %d: malformed, ignored\n", f.c_str(), line_num);
        continue;
      }
      int      id  = atoi(fsm.c_str() + 3);
      uint64_t val = strtoull(state.c_str(), NULL, 10);
      int src_line = 0, l;
      while (ls >> l) {
        if (l > 0 && (src_line == 0 || l < src_line)) src_line = l;
      }
      auto& log = _logs[module];
      if (!log.file.empty() && log.file != source) {
        fprintf(stderr, "<warning> unit '%s' appears in Silice FSM reports of both '%s' and '%s'\n",
          module.c_str(), log.file.c_str(), source.c_str());
      }
      log.file = source;
      log.fsms[id][val] = src_line;
    }
  }
}

// returns a label not used by the variables of a unit
string uniqueLabel(const t_silice_unit& unit, string label)
{
  bool clash = true;
  while (clash) {
    clash = false;
    for (auto& var : unit.vars) {
      clash = clash || (var.label == label);
    }
    if (clash) label = "_" + label;
  }
  return label;
}

// adds watches for the FSM state registers of the Silice units found in the netlist (q side)
void addSiliceFsmWatches(vector<t_silice_unit>& _units, const map<string, t_silice_fsm_log>& logs,
  const map<string, int>& indices, vector<t_watch>& _watches)
{
  for (auto& unit : _units) {
    if (unit.scope.empty()) continue;
    auto L = logs.find(unit.module);
    if (L == logs.end()) continue;
    unit.file = L->second.file;
    for (auto& f : L->second.fsms) {
      t_silice_fsm fsm;
      fsm.id    = f.first;
      fsm.lines = f.second;
      fsm.label = uniqueLabel(unit, "state" + to_string(fsm.id));
      vector<string> found;
      findSignalBits(unit.scope + "._q__idx_fsm" + to_string(fsm.id), indices, found);
      int width = 0;
      for (auto& signal : found) {
        width = max(width, index(signal) + 1);
      }
      if (width > 64) {
        fprintf(stderr, "<warning> FSM state register of '%s' is too wide (%d bits), source lines not traced\n",
          unit.scope.c_str(), width);
      }
      if (!found.empty()) {
        fsm.group = unit.scope + "." + fsm.label;
        for (auto& signal : found) {
          auto& w = add_watch(signal, indices, _watches);
          w.scope = unit.scope;
          w.label = fsm.label;
          w.group = fsm.group;
          w.fst_type = FST_VT_VCD_REG;
        }
      }
      unit.fsms.push_back(fsm);
    }
  }
}

// adds watches for all the variables of the Silice units found in the netlist
void addSiliceWatches(vector<t_silice_unit>& _units, const map<string, int>& indices, vector<t_watch>& _watches)
{
  for (auto& unit : _units) {
    if (unit.scope.empty()) continue;
    for (auto& var : unit.vars) {
      // use the d side of d/q pairs, fallback to other names if not in netlist
      vector<string> vnames = var.vnames;
      stable_sort(vnames.begin(), vnames.end(),
        [](const string& a, const string& b) { return a.substr(0, 3) == "_d_" && b.substr(0, 3) != "_d_"; });
      for (auto& vn : vnames) {
        vector<string> found;
        findSignalBits(unit.scope + "." + vn, indices, found);
        if (found.empty()) continue;
        var.group = unit.scope + "." + var.label;
        for (auto& signal : found) {
          auto& w = add_watch(signal, indices, _watches);
          w.scope = unit.scope;
          w.label = var.label;
          w.group = var.group;
          w.fst_type = var.usage == "ff" ? FST_VT_VCD_REG : FST_VT_VCD_WIRE;
        }
        break;
      }
    }
  }
}

// LLM assisted <end>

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


int main(int argc,const char **argv)
{
  bool silice_design = false;
  int num_cycles = 10000;
  const char *blif_path = "";

  fprintf(stderr, "<<<====----- Silixel v0.1 by @sylefeb -----====>>>\n");

  /// parse options
  int i = 1;
  while (i < argc) {
    if (strcmp(argv[i], "--silice") == 0) {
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
    fprintf(stderr, "no blif file on input (give one with --blif <filename>)\n");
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
  readDesign(blif_path, luts, brams, outbits, ones, indices);

  vector<int>   step_starts;
  vector<int>   step_ends;
  vector<uchar> depths;
  analyze(luts, brams, outbits, indices, ones, step_starts, step_ends, depths);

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
  simulInit_cpu(luts, brams, step_starts, step_ends, ones, computelists, outputs);

  /// automatically add all outputs as watches
  vector<t_watch> watches;
  vector<t_silice_unit> silice_units;
  if (silice_design) {
    // selection specialized to a silice design, using the Silice reports
    loadSiliceReports(blif_path, silice_reports, indices, silice_units);
    addSiliceWatches(silice_units, indices, watches);
    // FSM states and source lines, using the Silice FSM reports
    map<string, t_silice_fsm_log> fsm_logs;
    loadSiliceFsmLogs(blif_path, fsm_logs);
    addSiliceFsmWatches(silice_units, fsm_logs, indices, watches);
  } else {
    // selection for any other design
    for (auto signal : indices) {
      if (signal.first[0] != '$') {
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
  for (auto& unit : silice_units) {
    bool traced = false;
    for (auto& fsm : unit.fsms) {
      traced = traced || !fsm.group.empty();
    }
    if (!traced) continue;
    setFstScope(fst, unit.scope);
    for (auto& fsm : unit.fsms) {
      if (fsm.group.empty()) continue;
      fsm.fst_line = fstWriterCreateVar(fst, FST_VT_VCD_INTEGER, FST_VD_IMPLICIT, 32,
                                        uniqueLabel(unit, "line" + to_string(fsm.id)).c_str(), NULL);
    }
    unit.fst_file = fstWriterCreateVar(fst, FST_VT_GEN_STRING, FST_VD_IMPLICIT, 0,
                                       uniqueLabel(unit, "file").c_str(), NULL);
    unsetFstScope(fst, unit.scope);
  }
  auto fst_clock = fstWriterCreateVar(fst, FST_VT_VCD_REG, FST_VD_IMPLICIT, 1, "clock", NULL);

  LibSL::CppHelpers::Console::popCursor();
  LibSL::CppHelpers::Console::pushCursor();

  int anim = 0;
  Every ev(100);

  int cycles = 0;
  while (num_cycles == -1 || cycles < num_cycles) {

    if (has_reset) {
      if (cycles < 16) {
        simulSetSignal_cpu(indices.at("reset"), true, depths, (int)step_starts.size(), fanout, computelists, outputs);
      } else if (cycles == 16) {
        simulSetSignal_cpu(indices.at("reset"), false, depths, (int)step_starts.size(), fanout, computelists, outputs);
      }
    }

    fstWriterEmitTimeChange(fst, (cycles << 1) + 0);
    fstWriterEmitValueChange(fst, fst_clock, "0");
    simulCycle_cpu(luts, brams, depths, step_starts, step_ends, fanout, computelists, outputs);

    fstWriterEmitTimeChange(fst, (cycles << 1) + 1);
    fstWriterEmitValueChange(fst, fst_clock, "1");
    simulPosEdge_cpu(luts, depths, (int)step_starts.size(), fanout, computelists, outputs);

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
    // trace the source file of the units, and the source line of each FSM:
    // first line of the current state (0 if none)
    for (auto& unit : silice_units) {
      if (!unit.fst_file) continue;
      if (cycles == 0) {
        fstWriterEmitVariableLengthValueChange(fst, unit.fst_file, unit.file.c_str(), (uint32_t)unit.file.size());
      }
      for (auto& fsm : unit.fsms) {
        if (!fsm.fst_line) continue;
        int line = 0;
        const string& v = values[fsm.group];
        if (v.size() <= 64) {
          uint64_t state = 0;
          for (char c : v) {
            state = (state << 1) | (c == '1' ? 1 : 0);
          }
          auto L = fsm.lines.find(state);
          if (L != fsm.lines.end()) {
            line = L->second;
          }
        }
        if (cycles == 0 || line != fsm.line) {
          fstWriterEmitValueChange32(fst, fsm.fst_line, 32, (uint32_t)line);
          fsm.line = line;
        }
      }
    }
    if (console_out && silice_design) {
      // display all variables, outputs and inputs of all units
      for (auto& unit : silice_units) {
        fprintf(stderr, "%s (%s in %s)\n", unit.scope.empty() ? "<not found>" : unit.scope.c_str(), unit.name.c_str(), unit.report.c_str());
        for (auto& var : unit.vars) {
          const char *status = var.group.empty() ? (var.vnames.empty() ? "(unused)" : "(not in netlist)") : values[var.group].c_str();
          fprintf(stderr, "  %-6s %-38s %s\n", var.kind.c_str(), var.label.c_str(), status);
        }
        for (auto& fsm : unit.fsms) {
          if (fsm.group.empty()) {
            fprintf(stderr, "  %-6s %-38s (not in netlist)\n", "fsm", fsm.label.c_str());
          } else {
            fprintf(stderr, "  %-6s %-38s %s %s:%-6d\n", "fsm", fsm.label.c_str(),
              values[fsm.group].c_str(), unit.file.c_str(), fsm.line);
          }
        }
      }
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
