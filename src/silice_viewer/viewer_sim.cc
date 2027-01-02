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

#include <cstdio>
#include <sstream>

#include "viewer_sim.h"
#include "viewer_silice.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

int SimPorts::find(const vector<string>& names, int width)
{
  const map<string, int>& indices = m_Session.signalToIndex();
  for (const auto& n : names) {
    vector<int> sigs;
    auto I = indices.find(n);
    if (I != indices.end()) {
      sigs.push_back(I->second);
    } else {
      while (true) {
        auto B = indices.find(n + "[" + to_string(sigs.size()) + "]");
        if (B == indices.end()) break;
        sigs.push_back(B->second);
      }
    }
    if (sigs.empty() || (width > 0 && (int)sigs.size() != width)) continue;
    m_Ports.push_back(sigs);
    return (int)m_Ports.size() - 1;
  }
  return -1;
}

int SimPorts::concat(const vector<int>& bits)
{
  vector<int> sigs;
  for (int b : bits) {
    if (b < 0) return -1;
    sigs.insert(sigs.end(), m_Ports[b].begin(), m_Ports[b].end());
  }
  m_Ports.push_back(sigs);
  return (int)m_Ports.size() - 1;
}

uint64_t SimPorts::get(int port) const
{
  const vector<int>& sigs = m_Ports[port];
  uint64_t v = 0;
  for (int b = 0; b < (int)sigs.size() && b < 64; ++b) {
    v |= (uint64_t)m_Session.getSignal(sigs[b]) << b;
  }
  return v;
}

void SimPorts::set(int port, uint64_t v)
{
  const vector<int>& sigs = m_Ports[port];
  for (int b = 0; b < (int)sigs.size() && b < 64; ++b) {
    bool bit = (v >> b) & 1;
    if (m_Session.getSignal(sigs[b]) != bit) m_Session.setSignal(sigs[b], bit);
  }
}

int SimPorts::cycle() const
{
  return m_Session.cycle();
}

// -----------------------------------------------------------------------------

ViewerSim::ViewerSim(bool silice)
  : m_Silice(silice ? new SiliceSession() : NULL),
    m_Session(m_Silice ? m_Silice : new Session()),
    m_Ports(*m_Session)
{ }

void ViewerSim::load(const string& blif, const t_periph_options& opts)
{
  m_Blif = blif;
  m_Session->load(blif);
  // devices found on the ports of the design
  vector<unique_ptr<SimDevice> > created;
  createSimDevices(opts, created);
  for (auto& d : created) {
    if (d->bind(m_Ports)) {
      fprintf(stderr, "device: %s\n", d->name().c_str());
      m_Devices.push_back(move(d));
    }
  }
  if (!m_Devices.empty()) {
    m_Session->setCallback([this](bool clock_high) {
      for (auto& d : m_Devices) d->cycle(m_Ports, clock_high);
    });
  }
}

void ViewerSim::trace(t_trace& _trace)
{
  m_Out.reset(new LiveTrace(_trace, m_Blif));
  m_Session->trace(*m_Out);
  if (m_Silice) {
    istringstream sidecar(m_Silice->siliceInfo());
    applysiliceInfo(sidecar, _trace);
  }
}

void ViewerSim::trace(fstWriterContext *fst)
{
  m_Out.reset(new FstTraceOut(fst));
  m_Session->trace(*m_Out);
}

void ViewerSim::run(int n)
{
  for (int i = 0; i < n; ++i) {
    m_Session->step(*m_Out);
  }
}

void ViewerSim::views(vector<unique_ptr<Peripheral> >& _views)
{
  for (auto& d : m_Devices) {
    if (Peripheral *v = d->view()) _views.push_back(unique_ptr<Peripheral>(v));
  }
}

uint64_t ViewerSim::historyBytes() const
{
  uint64_t n = 0;
  for (const auto& d : m_Devices) n += d->historyBytes();
  return n;
}

void ViewerSim::forget(uint64_t t)
{
  for (auto& d : m_Devices) d->forget(t);
}

// LLM assisted <end>
