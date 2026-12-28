// @sylefeb, destination of the traced values
// LLM assisted reorg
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

#include <string>
#include <cstdint>
using namespace std;

#include "fstapi/fstapi.h"

// destination of the traced values: an FST file, or the trace of silixel_silice
// (handles start at 1, FST types and directions as in fstapi)
class TraceOut
{
public:
  virtual ~TraceOut() {}
  virtual void      scope(const string& name) = 0;
  virtual void      upscope() = 0;
  // new variable, or an alias of the variable with handle alias (if not 0)
  virtual fstHandle createVar(fstHandle alias, const string& name, int width, fstVarType type) = 0;
  virtual void      time(uint64_t t) = 0;
  // value as a string of bits, MSB first
  virtual void      value(fstHandle h, const char *bits) = 0;
  virtual void      value32(fstHandle h, int width, uint32_t v) = 0;
  // variable length value (strings)
  virtual void      varlen(fstHandle h, const char *v, uint32_t len) = 0;
};

// FST file writer
class FstTraceOut : public TraceOut
{
public:
  FstTraceOut(fstWriterContext *fst) : m_Fst(fst) {}
  void      scope(const string& name) override
  {
    fstWriterSetScope(m_Fst, FST_ST_VCD_MODULE, name.c_str(), NULL);
  }
  void      upscope() override { fstWriterSetUpscope(m_Fst); }
  fstHandle createVar(fstHandle alias, const string& name, int width, fstVarType type) override
  {
    return fstWriterCreateVar(m_Fst, type, FST_VD_IMPLICIT, width, name.c_str(), alias);
  }
  void      time(uint64_t t) override                         { fstWriterEmitTimeChange(m_Fst, t); }
  void      value(fstHandle h, const char *bits) override      { fstWriterEmitValueChange(m_Fst, h, bits); }
  void      value32(fstHandle h, int width, uint32_t v) override { fstWriterEmitValueChange32(m_Fst, h, width, v); }
  void      varlen(fstHandle h, const char *v, uint32_t len) override
  {
    fstWriterEmitVariableLengthValueChange(m_Fst, h, v, len);
  }
private:
  fstWriterContext *m_Fst;
};
