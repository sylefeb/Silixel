// @sylefeb, watched signals of silixel_trace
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

#include "fstapi/fstapi.h"

typedef struct {
  string     name;
  string     base_name;
  string     scope;     // hierarchical scope (dot separated)
  string     group_id;     // key to group the bits of a variable
  string     label;     // display name
  int        bit_index;
  int        lut_index;
  fstHandle  fst_handle;
  fstVarType fst_type;
} t_watch;

class TraceOut;

// helpers, defined in session.cc
string   base_name(string str);
string   scope_name(string str);
int      index(string str);
t_watch& add_watch(string signal, const map<string, int>& indices, vector<t_watch> &_watches);
void     setFstScope(TraceOut& out, string scope);
void     unsetFstScope(TraceOut& out, string scope);
// renames a top-level scope of the netlist in the FST trace
void     renameFstRoot(string node, string name);
// scope of the netlist as written in the FST trace
string   fstScope(string scope);
