// @sylefeb, trace of silixel_silice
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
#include <cstring>
#include <cstdlib>
#include <algorithm>

#include "viewer_trace.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

static bool startsWith(const string& s, const char *prefix)
{
  return s.compare(0, strlen(prefix), prefix) == 0;
}

// true if s is prefix followed by digits only
static bool isIndexed(const string& s, const char *prefix, int& _id)
{
  size_t n = strlen(prefix);
  if (s.size() <= n || !startsWith(s, prefix)) return false;
  for (size_t i = n; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
  }
  _id = atoi(s.c_str() + n);
  return true;
}

// -----------------------------------------------------------------------------

static void storeValue(t_trace& _trace, uint64_t time, fstHandle h, const char *v, uint32_t len)
{
  if (h >= _trace.changes.size()) return;
  t_changes& c = _trace.changes[h];
  if (c.narrow) {
    uint64_t bits = 0;
    uint8_t  xz   = 0;
    for (uint32_t i = 0; i < len; ++i) {
      bits = (bits << 1) | (v[i] == '1' ? 1 : 0);
      xz   = xz | (v[i] != '0' && v[i] != '1');
    }
    if (!c.times.empty() && c.values.back() == bits && c.xz.back() == xz) return;
    if (!c.times.empty() && c.times.back() == time) {
      // same time: keep the last value
      c.values.back() = bits; c.xz.back() = xz;
      return;
    }
    c.times.push_back(time);
    c.values.push_back(bits);
    c.xz.push_back(xz);
  } else {
    string s(v, len);
    if (!c.times.empty() && c.strs.back() == s) return;
    if (!c.times.empty() && c.times.back() == time) {
      c.strs.back() = s;
      return;
    }
    c.times.push_back(time);
    c.strs.push_back(s);
  }
}

// -----------------------------------------------------------------------------

static bool isString(int fst_type)
{
  return fst_type == FST_VT_GEN_STRING || fst_type == FST_VT_VCD_REAL
      || fst_type == FST_VT_VCD_REAL_PARAMETER || fst_type == FST_VT_VCD_REALTIME
      || fst_type == FST_VT_SV_SHORTREAL;
}

LiveTrace::LiveTrace(t_trace& trace, const string& path) : m_Trace(trace)
{
  m_Trace = t_trace();
  m_Trace.path = path;
  m_Trace.scopes.push_back(t_scope());
  m_Trace.scopes[0].depth = -1;
  m_Trace.changes.resize(1); // handles start at 1
  m_Stack.push_back(0);
}

// scopes reopened several times are merged
void LiveTrace::scope(const string& name)
{
  int    parent = m_Stack.back();
  string full   = parent == 0 ? name : m_Trace.scopes[parent].path + "." + name;
  auto   S      = m_ScopeIds.find(full);
  int    id;
  if (S == m_ScopeIds.end()) {
    id = (int)m_Trace.scopes.size();
    t_scope s;
    s.path   = full;
    s.name   = name;
    s.parent = parent;
    s.depth  = m_Trace.scopes[parent].depth + 1;
    m_Trace.scopes.push_back(s);
    m_Trace.scopes[parent].children.push_back(id);
    m_ScopeIds[full] = id;
  } else {
    id = S->second;
  }
  m_Stack.push_back(id);
}

void LiveTrace::upscope()
{
  if (m_Stack.size() > 1) m_Stack.pop_back();
}

fstHandle LiveTrace::createVar(fstHandle alias, const string& name, int width, fstVarType type)
{
  t_var v;
  v.name     = name;
  v.scope    = m_Stack.back();
  v.fst_type = type;
  v.width    = isString(type) ? 0 : width;
  if (alias == 0) {
    v.handle = (int)m_Trace.changes.size();
    m_Trace.changes.push_back(t_changes());
    m_Trace.changes.back().narrow = !isString(type) && width <= 64;
  } else {
    v.handle = (int)alias;
  }
  m_Trace.scopes[v.scope].vars.push_back((int)m_Trace.vars.size());
  m_Trace.vars.push_back(v);
  return (fstHandle)v.handle;
}

void LiveTrace::time(uint64_t t)
{
  m_Time        = t;
  m_Trace.t_end = max(m_Trace.t_end, t);
}

void LiveTrace::value(fstHandle h, const char *bits)
{
  storeValue(m_Trace, m_Time, h, bits, (uint32_t)strlen(bits));
}

void LiveTrace::value32(fstHandle h, int width, uint32_t v)
{
  char bits[33];
  width = max(1, min(32, width));
  for (int b = 0; b < width; ++b) bits[b] = ((v >> (width - 1 - b)) & 1) ? '1' : '0';
  storeValue(m_Trace, m_Time, h, bits, (uint32_t)width);
}

void LiveTrace::varlen(fstHandle h, const char *v, uint32_t len)
{
  storeValue(m_Trace, m_Time, h, v, len);
}

// -----------------------------------------------------------------------------

static bool fileExists(const string& path)
{
  FILE *f = fopen(path.c_str(), "rb");
  if (f == NULL) return false;
  fclose(f);
  return true;
}

static string fileName(const string& path)
{
  size_t slash = path.find_last_of("/\\");
  return slash == string::npos ? path : path.substr(slash + 1);
}

static string fileDir(const string& path)
{
  size_t slash = path.find_last_of("/\\");
  return slash == string::npos ? "./" : path.substr(0, slash + 1);
}

// locates a source file: as given, then by name in the parent directory of the
// blif file, the blif directory, and the same relative to the trace
static string resolveSource(const t_trace& trace, const string& file)
{
  if (file.empty() || fileExists(file)) return file;
  string name = fileName(file);
  vector<string> dirs;
  if (!trace.blif.empty()) {
    dirs.push_back(fileDir(trace.blif) + "../");
    dirs.push_back(fileDir(trace.blif));
  }
  dirs.push_back(fileDir(trace.path) + "../");
  dirs.push_back(fileDir(trace.path));
  for (auto& d : dirs) {
    if (fileExists(d + name)) return d + name;
  }
  return file;
}

static int roleOrder(e_role r)
{
  switch (r) {
  case e_Clock:  return 0;
  case e_Reset:  return 1;
  case e_Input:  return 2;
  case e_Output: return 3;
  case e_Var:    return 4;
  case e_State:  return 5;
  case e_Line:   return 6;
  default:       return 7;
  }
}

void finalizeTrace(t_trace& _trace)
{
  // roles from the names, for scopes not described in the sidecar
  for (auto& v : _trace.vars) {
    if (_trace.scopes[v.scope].unit) continue;
    int id;
    if (v.width == 1 && (v.name == "clock" || v.name == "clk" || startsWith(v.name, "clock") || startsWith(v.name, "clk"))) {
      v.role = e_Clock;
    } else if (v.width == 1 && (v.name == "reset" || v.name == "rst" || startsWith(v.name, "reset"))) {
      v.role = e_Reset;
    } else if (v.fst_type == FST_VT_VCD_INTEGER && isIndexed(v.name, "line", id)) {
      v.role = e_Line; v.fsm = id;
    } else if (isIndexed(v.name, "state", id)) {
      v.role = e_State; v.fsm = id;
    } else if (v.fst_type == FST_VT_GEN_STRING && v.name == "file") {
      v.role = e_File;
    }
  }
  // source files
  for (auto& s : _trace.scopes) {
    if (s.source.empty()) {
      for (int vi : s.vars) {
        const t_var& v = _trace.vars[vi];
        const t_changes& c = _trace.changes[v.handle];
        if (v.role == e_File && !c.strs.empty()) s.source = c.strs.front();
      }
    }
    s.source = resolveSource(_trace, s.source);
  }
  // display order: by role
  for (auto& s : _trace.scopes) {
    stable_sort(s.vars.begin(), s.vars.end(), [&](int a, int b) {
      return roleOrder(_trace.vars[a].role) < roleOrder(_trace.vars[b].role);
    });
  }
  // top module: the Silice main unit, or the shallowest scope with ports
  _trace.top = -1;
  for (int s = 0; s < (int)_trace.scopes.size(); ++s) {
    const t_scope& sc = _trace.scopes[s];
    if (!sc.unit || sc.module != "M_main") continue;
    if (_trace.top < 0 || sc.depth < _trace.scopes[_trace.top].depth) _trace.top = s;
  }
  if (_trace.top < 0) {
    for (const auto& v : _trace.vars) {
      if (v.role != e_Input && v.role != e_Output) continue;
      if (_trace.top < 0 || _trace.scopes[v.scope].depth < _trace.scopes[_trace.top].depth) _trace.top = v.scope;
    }
  }
  // design clock: shallowest clock
  _trace.clock = -1;
  for (int i = 0; i < (int)_trace.vars.size(); ++i) {
    const t_var& v = _trace.vars[i];
    if (v.role != e_Clock || !_trace.changes[v.handle].narrow) continue;
    if (_trace.clock < 0 || _trace.scopes[v.scope].depth < _trace.scopes[_trace.vars[_trace.clock].scope].depth) {
      _trace.clock = i;
    }
  }
  _trace.posedges.clear();
  extendTrace(_trace, _trace.t_start);
}

void extendTrace(t_trace& _trace, uint64_t t_from)
{
  if (_trace.clock < 0) return;
  const t_changes& c = _trace.changes[_trace.vars[_trace.clock].handle];
  for (int i = max(1, changeFrom(c, t_from)); i < (int)c.times.size(); ++i) {
    if (!_trace.posedges.empty() && c.times[i] <= _trace.posedges.back()) continue;
    if ((c.values[i] & 1) && !(c.values[i - 1] & 1)) _trace.posedges.push_back(c.times[i]);
  }
}

uint64_t traceBytes(const t_trace& trace)
{
  uint64_t n = trace.posedges.capacity() * sizeof(uint64_t);
  for (const auto& c : trace.changes) {
    n += (c.times.capacity() + c.values.capacity()) * sizeof(uint64_t) + c.xz.capacity()
       + c.strs.capacity() * sizeof(string);
  }
  return n;
}

uint64_t halfTime(const t_trace& trace)
{
  uint64_t t = trace.t_start + (trace.t_end - trace.t_start) / 2;
  const auto& pe = trace.posedges;
  auto I = lower_bound(pe.begin(), pe.end(), t);
  return I != pe.end() ? *I : t;
}

void forgetTrace(t_trace& _trace, uint64_t t)
{
  t = min(t, _trace.t_end);
  if (t <= _trace.t_start) return;
  for (auto& c : _trace.changes) {
    int i = changeAt(c, t); // value at t
    if (i < 0) continue;
    if (i > 0) {
      keepFrom(c.times, i);
      if (c.narrow) { keepFrom(c.values, i); keepFrom(c.xz, i); }
      else          { keepFrom(c.strs, i); }
    }
    c.times[0] = t;
  }
  auto& pe = _trace.posedges;
  size_t k = lower_bound(pe.begin(), pe.end(), t) - pe.begin();
  keepFrom(pe, k);
  _trace.cycle0 += (int64_t)k;
  _trace.t_start = t;
}

// -----------------------------------------------------------------------------

int changeAt(const t_changes& c, uint64_t t)
{
  return (int)(upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin()) - 1;
}

int changeFrom(const t_changes& c, uint64_t t)
{
  return (int)(lower_bound(c.times.begin(), c.times.end(), t) - c.times.begin());
}

bool nextChange(const t_changes& c, uint64_t t, uint64_t& _next)
{
  auto I = upper_bound(c.times.begin(), c.times.end(), t);
  if (I == c.times.end()) return false;
  _next = *I;
  return true;
}

bool prevChange(const t_changes& c, uint64_t t, uint64_t& _prev)
{
  auto I = lower_bound(c.times.begin(), c.times.end(), t);
  if (I == c.times.begin()) return false;
  _prev = *(--I);
  return true;
}

// -----------------------------------------------------------------------------

static string binToHex(const string& bits)
{
  string hex;
  int n = (int)bits.size();
  for (int e = n; e > 0; e -= 4) {
    int  d  = 0;
    bool xz = false;
    for (int b = max(0, e - 4); b < e; ++b) {
      d  = (d << 1) | (bits[b] == '1' ? 1 : 0);
      xz = xz || (bits[b] != '0' && bits[b] != '1');
    }
    hex.insert(hex.begin(), xz ? 'x' : "0123456789abcdef"[d]);
  }
  return hex;
}

string formatValue(const t_changes& c, int i, int width, e_radix radix)
{
  if (i < 0 || i >= (int)c.times.size()) return "";
  if (!c.narrow) {
    const string& s = c.strs[i];
    if (width == 0 || radix == e_Bin) return s;
    return binToHex(s);
  }
  if (c.xz[i]) return "x";
  uint64_t v = c.values[i];
  char buf[72];
  switch (radix) {
  case e_Dec:
    snprintf(buf, sizeof(buf), "%llu", (unsigned long long)v);
    return buf;
  case e_Bin: {
    int w = max(1, width);
    for (int b = 0; b < w; ++b) buf[b] = ((v >> (w - 1 - b)) & 1) ? '1' : '0';
    buf[w] = '\0';
    return buf; }
  default:
    snprintf(buf, sizeof(buf), "%llx", (unsigned long long)v);
    return buf;
  }
}

// LLM assisted <end>

// -----------------------------------------------------------------------------
