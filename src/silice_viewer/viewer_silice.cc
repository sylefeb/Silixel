// @sylefeb, Silice sidecar for silixel_silice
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
#include <sstream>

#include "viewer_silice.h"

// LLM assisted <start>

// format, paths last on a line:
//   silixel 1
//   blif <path>
//   unit <scope> <module> <report>
//     clock <label> <domain>
//     reset <label>
//     var <label> <kind> <usage>
//     fsm <id> <state label> <line label>
//     file <label> <path>

static string restOfLine(istringstream& ls)
{
  string rest;
  getline(ls, rest);
  size_t s = rest.find_first_not_of(" \t");
  rest = s == string::npos ? "" : rest.substr(s);
  while (!rest.empty() && (rest.back() == '\r' || rest.back() == ' ')) rest.pop_back();
  return rest;
}

static t_var *findVar(t_trace& _trace, int scope, const string& name)
{
  if (scope < 0) return NULL;
  for (int v : _trace.scopes[scope].vars) {
    if (_trace.vars[v].name == name) return &_trace.vars[v];
  }
  return NULL;
}

void applysiliceInfo(istream& f, t_trace& _trace)
{
  map<string, int> scope_ids;
  for (int s = 0; s < (int)_trace.scopes.size(); ++s) {
    scope_ids[_trace.scopes[s].path] = s;
  }
  int    scope = -1;
  string line;
  while (getline(f, line)) {
    istringstream ls(line);
    string key;
    if (!(ls >> key)) continue;
    if (key == "blif") {
      _trace.blif = restOfLine(ls);
    } else if (key == "unit") {
      string spath, module;
      ls >> spath >> module;
      auto S = scope_ids.find(spath);
      scope  = S == scope_ids.end() ? -1 : S->second;
      if (scope >= 0) {
        _trace.scopes[scope].unit   = true;
        _trace.scopes[scope].module = module;
      }
    } else if (scope >= 0) {
      string label;
      ls >> label;
      if (key == "clock") {
        if (t_var *v = findVar(_trace, scope, label)) v->role = e_Clock;
      } else if (key == "reset") {
        if (t_var *v = findVar(_trace, scope, label)) v->role = e_Reset;
      } else if (key == "var") {
        string kind, usage;
        ls >> kind >> usage;
        if (t_var *v = findVar(_trace, scope, label)) {
          v->role  = kind == "input" ? e_Input : kind == "output" ? e_Output : e_Var;
          v->usage = usage;
        }
      } else if (key == "fsm") {
        // label is the FSM index
        string state, ln;
        ls >> state >> ln;
        int id = atoi(label.c_str());
        if (t_var *v = findVar(_trace, scope, state)) { v->role = e_State; v->fsm = id; }
        if (t_var *v = findVar(_trace, scope, ln))    { v->role = e_Line;  v->fsm = id; }
      } else if (key == "file") {
        if (t_var *v = findVar(_trace, scope, label)) v->role = e_File;
        _trace.scopes[scope].source = restOfLine(ls);
      }
    }
  }
}

// LLM assisted <end>
