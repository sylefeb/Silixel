// @sylefeb, simulation driven by silixel_silice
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
#include <memory>
using namespace std;

#include "silixel_silice.h"
#include "viewer_trace.h"
#include "viewer_periph.h"

// LLM assisted <start>

// simulation of the design with its devices, appending to the trace
// (load, then one of the two trace, then run)
class ViewerSim
{
public:
  // (silice: Silice design, described by its reports)
  ViewerSim(bool silice);
  // loads the design and binds the devices
  void load(const string& blif, const t_periph_options& opts);
  // traces in memory, for the view (with the Silice description if any)
  void trace(t_trace& _trace);
  // traces in an FST file (closed by the caller)
  void trace(fstWriterContext *fst);
  // simulates n more cycles
  void run(int n);
  int  cycle() const { return m_Session->cycle(); }
  // views of the devices
  void views(vector<unique_ptr<Peripheral> >& _views);
  // memory allocated for the history of the devices, in bytes
  uint64_t historyBytes() const;
  // forgets the history of the devices before trace time t
  void forget(uint64_t t);

private:
  SiliceSession        *m_Silice; // m_Session if a Silice design, NULL otherwise
  unique_ptr<Session>   m_Session;
  SimPorts              m_Ports;
  string                m_Blif;
  unique_ptr<TraceOut>  m_Out;
  vector<unique_ptr<SimDevice> > m_Devices;
};

// LLM assisted <end>
