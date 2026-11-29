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

#include "../session.h"
#include "viewer_trace.h"
#include "viewer_periph.h"

// LLM assisted <start>

// simulation of the design with its devices, appending to the trace
class ViewerSim
{
public:
  ViewerSim() : m_Ports(m_Session) {}
  // loads the design, binds the devices and declares the trace
  // (with the Silice description if silice)
  void load(const string& blif, bool silice, const t_periph_options& opts, t_trace& _trace);
  // simulates n more cycles
  void run(int n);
  int  cycle() const { return m_Session.cycle(); }
  // views of the devices
  void views(vector<unique_ptr<Peripheral> >& _views);
  // memory allocated for the history of the devices, in bytes
  uint64_t historyBytes() const;
  // forgets the history of the devices before trace time t
  void forget(uint64_t t);

private:
  Session          m_Session;
  SimPorts              m_Ports;
  unique_ptr<LiveTrace> m_Live;
  vector<unique_ptr<SimDevice> > m_Devices;
};

// LLM assisted <end>
