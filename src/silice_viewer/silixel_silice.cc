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
// --------------------------------------------------------------

#include <LibSL.h>

#include <cstdlib>
#include <cstdio>
#include <vector>
#include <fstream>
#include <algorithm>
#include <iterator>
#include <string>
#include <sstream>
#ifdef _MSC_VER
#include <direct.h>
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

using namespace std;

#include "../blif.h"
#include "silixel_silice.h"

// -----------------------------------------------------------------------------

// LLM assisted <start>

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

// finds the Silice .vio.log reports in the directory of the blif file, false if none
bool findSiliceReports(string blif_path, vector<string>& _paths)
{
  string dir = fileDir(blif_path);
  vector<string> files;
  try {
    LibSL::System::File::listFiles(dir.c_str(), files);
  } catch (...) {
    return false;
  }
  sort(files.begin(), files.end());
  const string ext = ".vio.log";
  for (auto& f : files) {
    if (f.size() > ext.size() && f.compare(f.size() - ext.size(), ext.size(), ext) == 0) {
      _paths.push_back(dir + f);
    }
  }
  return !_paths.empty();
}

// lists the Silice .vio.log reports in the directory of the blif file, exits if none
void listSiliceReports(string blif_path, vector<string>& _paths)
{
  string dir = fileDir(blif_path);
  if (!findSiliceReports(blif_path, _paths)) {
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
    // units below the root are named M_<root unit>_<instance path>
    unit.root = unit.name.compare(0, 2, "M_") != 0;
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
      if ((ls >> var.port) && var.port != "comb" && var.port != "reg") {
        fprintf(stderr, "<warning> Silice report '%s', line %d: unknown output type '%s', ignored\n", path.c_str(), line_num, var.port.c_str());
        var.port.clear();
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
  // Verilog module name of the root unit, from the .alg.log report:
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
    if (unit.root) unit.module = root_module;
  }
}

// A report describes a root unit (e.g. main) and the units instantiated below it,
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
  string root_name;
  for (auto& unit : report.units) {
    if (unit.root) { root_name = unit.name; continue; }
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
    } else if (root_units.count(root_name)) {
      root_unit = root_name;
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
      if (unit.root) {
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

// watch group of a label in a unit scope
// (labels may contain '.', e.g. inst.var in the parent of inst)
string groupId(string scope, string label)
{
  return scope + ":" + label;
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
        fsm.group = groupId(unit.scope, fsm.label);
        for (auto& signal : found) {
          auto& w    = add_watch(signal, indices, _watches);
          w.scope    = unit.scope;
          w.label    = fsm.label;
          w.group_id = fsm.group;
          w.fst_type = FST_VT_VCD_REG;
        }
      }
      unit.fsms.push_back(fsm);
    }
  }
}

// watches a signal (clock or reset) of a Silice unit, false if not in the netlist
// _label and _group are its display name and its watch group
bool addSiliceSignal(const t_silice_unit& unit, string name, const map<string, int>& indices,
  string& _label, string& _group, vector<t_watch>& _watches)
{
  vector<string> found;
  findSignalBits(unit.scope + "." + name, indices, found);
  if (found.empty()) return false;
  _label = uniqueLabel(unit, name);
  _group = groupId(unit.scope, _label);
  for (auto& signal : found) {
    auto& w    = add_watch(signal, indices, _watches);
    w.scope    = unit.scope;
    w.label    = _label;
    w.group_id = _group;
    w.fst_type = FST_VT_VCD_WIRE;
  }
  return true;
}

// watches the clock and reset of the Silice units found in the netlist
void addSiliceClocksResets(vector<t_silice_unit>& _units, const map<string, int>& indices, vector<t_watch>& _watches)
{
  for (auto& unit : _units) {
    if (unit.scope.empty()) continue;
    string group;
    addSiliceSignal(unit, "clock", indices, unit.clock, group, _watches);
    addSiliceSignal(unit, "reset", indices, unit.reset, unit.reset_group, _watches);
  }
}

// adds watches for all the variables of the Silice units found in the netlist
void addSiliceWatches(vector<t_silice_unit>& _units, const map<string, int>& indices, vector<t_watch>& _watches)
{
  for (auto& unit : _units) {
    if (unit.scope.empty()) continue;
    for (auto& var : unit.vars) {
      // use the d side of d/q pairs, or the q side for a registered output (its port),
      // fallback to other names if not in netlist
      string side = var.port == "reg" ? "_q_" : "_d_";
      vector<string> vnames = var.vnames;
      stable_sort(vnames.begin(), vnames.end(),
        [&](const string& a, const string& b) { return a.substr(0, 3) == side && b.substr(0, 3) != side; });
      for (auto& vn : vnames) {
        vector<string> found;
        findSignalBits(unit.scope + "." + vn, indices, found);
        if (found.empty()) continue;
        var.group = groupId(unit.scope, var.label);
        for (auto& signal : found) {
          auto& w    = add_watch(signal, indices, _watches);
          w.scope    = unit.scope;
          w.label    = var.label;
          w.group_id = var.group;
          w.fst_type = var.usage == "ff" ? FST_VT_VCD_REG : FST_VT_VCD_WIRE;
        }
        break;
      }
    }
  }
}

// loads the Silice reports and adds watches for the units found in the netlist
void addSiliceDesign(string blif_path, const vector<string>& reports, const map<string, int>& indices,
  vector<t_silice_unit>& _units, vector<t_watch>& _watches)
{
  loadSiliceReports(blif_path, reports, indices, _units);
  // the root unit instanced by the Silice top module (__main) appears with its own name
  for (auto& unit : _units) {
    if (unit.root && unit.scope == "__main") renameFstRoot(unit.scope, unit.name);
  }
  addSiliceClocksResets(_units, indices, _watches);
  addSiliceWatches(_units, indices, _watches);
  // FSM states and source lines, using the Silice FSM reports
  map<string, t_silice_fsm_log> fsm_logs;
  loadSiliceFsmLogs(blif_path, fsm_logs);
  addSiliceFsmWatches(_units, fsm_logs, indices, _watches);
}

// declares in the FST trace the source file of the units with a traced FSM,
// and the source line of each traced FSM
void addSiliceFstSources(TraceOut& out, vector<t_silice_unit>& _units)
{
  for (auto& unit : _units) {
    bool traced = false;
    for (auto& fsm : unit.fsms) {
      traced = traced || !fsm.group.empty();
    }
    if (!traced) continue;
    setFstScope(out, unit.scope);
    for (auto& fsm : unit.fsms) {
      if (fsm.group.empty()) continue;
      fsm.line_label = uniqueLabel(unit, "line" + to_string(fsm.id));
      fsm.fst_line   = out.createVar(0, fsm.line_label, 32, FST_VT_VCD_INTEGER);
    }
    unit.file_label = uniqueLabel(unit, "file");
    unit.fst_file   = out.createVar(0, unit.file_label, 0, FST_VT_GEN_STRING);
    unsetFstScope(out, unit.scope);
  }
}

// traces the source file of the units, and the source line of each FSM:
// first line of the current state (0 if none)
void traceSiliceSources(TraceOut& out, vector<t_silice_unit>& _units, map<string, string>& values, bool first)
{
  for (auto& unit : _units) {
    if (!unit.fst_file) continue;
    if (first) {
      out.varlen(unit.fst_file, unit.file.c_str(), (uint32_t)unit.file.size());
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
      if (first || line != fsm.line) {
        out.value32(fsm.fst_line, 32, (uint32_t)line);
        fsm.line = line;
      }
    }
  }
}

// displays all variables, outputs and inputs of all units
void printSiliceUnits(const vector<t_silice_unit>& units, map<string, string>& values)
{
  for (auto& unit : units) {
    fprintf(stderr, "%s (%s in %s)\n", unit.scope.empty() ? "<not found>" : unit.scope.c_str(), unit.name.c_str(), unit.report.c_str());
    if (!unit.reset.empty()) {
      fprintf(stderr, "  %-6s %-38s %s\n", "input", unit.reset.c_str(), values[unit.reset_group].c_str());
    }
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
}

bool isAbsolutePath(string path)
{
  return !path.empty() && (path[0] == '/' || path[0] == '\\' || (path.size() > 1 && path[1] == ':'));
}

// removes the '.' and 'dir/..' elements of a path, separators become '/'
string normalizePath(string path)
{
  replace(path.begin(), path.end(), '\\', '/');
  string root;
  if (path.size() > 1 && path[1] == ':') {
    root = path.substr(0, 2);
    path = path.substr(2);
  }
  if (!path.empty() && path[0] == '/') root += "/";
  vector<string> elems, kept;
  split(path, '/', elems);
  for (auto& e : elems) {
    if (e.empty() || e == ".") continue;
    if (e == ".." && !kept.empty() && kept.back() != "..") {
      kept.pop_back();
    } else if (e != ".." || root.empty()) {
      kept.push_back(e);
    }
  }
  return root + joinPath(kept, 0, (int)kept.size(), "/");
}

string absolutePath(string path)
{
  if (isAbsolutePath(path)) return normalizePath(path);
  char cwd[4096];
  if (getcwd(cwd, sizeof(cwd)) == NULL) return normalizePath(path);
  return normalizePath(string(cwd) + "/" + path);
}

// locates the source file of a unit: an absolute path is kept, otherwise the
// file is searched in the Silice source lists (*.files.log next to the blif
// file), and is otherwise assumed to be in the parent directory of the blif file
string resolveSiliceSource(string blif_path, string file, const vector<string>& file_lists)
{
  if (isAbsolutePath(file)) return file;
  for (auto& src : file_lists) {
    if (fileName(src) == fileName(file) && LibSL::System::File::exists(src.c_str())) {
      return src;
    }
  }
  return normalizePath(fileDir(absolutePath(blif_path)) + "../" + file);
}

// Silice description of the trace (units, roles of the signals, source files)
string siliceInfo(string blif_path, string fst_root, const vector<t_silice_unit>& units)
{
  ostringstream f;
  // source files listed by Silice
  vector<string> file_lists;
  {
    string dir = fileDir(blif_path);
    vector<string> files;
    try {
      LibSL::System::File::listFiles(dir.c_str(), files);
    } catch (...) { }
    sort(files.begin(), files.end());
    const string ext = ".files.log";
    for (auto& fl : files) {
      if (fl.size() <= ext.size() || fl.compare(fl.size() - ext.size(), ext.size(), ext) != 0) continue;
      ifstream in(dir + fl);
      string line;
      while (getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) file_lists.push_back(line);
      }
    }
  }
  f << "silixel 1\n";
  f << "blif " << absolutePath(blif_path) << "\n";
  for (auto& unit : units) {
    if (unit.scope.empty()) continue;
    f << "unit " << fst_root << "." << fstScope(unit.scope) << " " << unit.module << " " << unit.report << "\n";
    if (!unit.clock.empty()) {
      f << "  clock " << unit.clock << "\n";
    }
    if (!unit.reset.empty()) {
      f << "  reset " << unit.reset << "\n";
    }
    for (auto& var : unit.vars) {
      if (var.group.empty()) continue;
      f << "  var " << var.label << " " << var.kind << " " << var.usage << "\n";
    }
    for (auto& fsm : unit.fsms) {
      if (fsm.group.empty()) continue;
      f << "  fsm " << fsm.id << " " << fsm.label << " " << (fsm.line_label.empty() ? "#" : fsm.line_label) << "\n";
    }
    if (unit.fst_file) {
      f << "  file " << unit.file_label << " " << resolveSiliceSource(blif_path, unit.file, file_lists) << "\n";
    }
  }
  return f.str();
}

// -----------------------------------------------------------------------------

void SiliceSession::selectWatches()
{
  vector<string> reports;
  listSiliceReports(m_Blif, reports);
  addSiliceDesign(m_Blif, reports, m_Indices, m_Units, m_Watches);
}

void SiliceSession::traceSetup(TraceOut& out)
{
  addSiliceFstSources(out, m_Units);
}

void SiliceSession::traceStep(TraceOut& out)
{
  traceSiliceSources(out, m_Units, m_Values, m_Cycle == 0);
}

string SiliceSession::siliceInfo() const
{
  return ::siliceInfo(m_Blif, "top", m_Units);
}

// LLM assisted <end>

// -----------------------------------------------------------------------------
