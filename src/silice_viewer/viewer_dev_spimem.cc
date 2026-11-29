// @sylefeb, (Q)SPI memories simulated with the design, for silixel_silice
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
#include <algorithm>

#include "viewer_dev_spimem.h"
#include "viewer_style.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

SpiMem::SpiMem(const string& name, const string& prefix, size_t size)
  : m_Name(name), m_Prefix(prefix), m_Mem(size, 0)
{
}

bool SpiMem::load(const string& spec, string& _err)
{
  string path;
  size_t offset;
  if (!parseLoadSpec(spec, path, offset, _err)) return false;
  FILE *f = fopen(path.c_str(), "rb");
  if (f == NULL) {
    _err = "cannot open '" + path + "'";
    return false;
  }
  if (offset < m_Mem.size()) {
    size_t n = fread(m_Mem.data() + offset, 1, m_Mem.size() - offset, f);
    fprintf(stderr, "%s: %zu bytes from %s at 0x%zx\n", m_Name.c_str(), n, path.c_str(), offset);
  }
  fclose(f);
  return true;
}

bool SpiMem::bind(SimPorts& io)
{
  const string& p = m_Prefix;
  m_ClkP = io.find({p + "clk", p + "sclk", p + "sck"}, 1);
  m_Csn  = io.find({p + "csn", p + "cs_n", p + "cs"}, 1);
  if (m_ClkP < 0 || m_Csn < 0) return false;
  // QSPI: vector or per-bit ports, with the names of the Silice split inouts
  auto quadPort = [&](const string& dir) {
    int v = io.find({p + "io_" + dir, "inout_" + p + "io_" + dir}, 4);
    if (v >= 0) return v;
    vector<int> bits;
    for (int b = 0; b < 4; ++b) {
      string n = p + "io" + to_string(b) + "_" + dir;
      bits.push_back(io.find({n, "inout_" + n}, 1));
    }
    return io.concat(bits);
  };
  m_IoO  = quadPort("o");
  m_IoI  = quadPort("i");
  m_IoOe = quadPort("oe");
  if (m_IoO >= 0 && m_IoI >= 0) {
    m_Pins = "QSPI " + p + "*";
    return true;
  }
  m_IoO  = m_IoI = m_IoOe = -1;
  m_Mosi = io.find({p + "mosi", p + "si", p + "io0"}, 1);
  m_Miso = io.find({p + "miso", p + "so", p + "io1"}, 1);
  if (m_Mosi >= 0 && m_Miso >= 0) {
    m_Pins = "SPI " + p + "*";
    return true;
  }
  return false;
}

// -----------------------------------------------------------------------------

int SpiMem::lines() const
{
  switch (m_Phase) {
  case e_Cmd:  return m_Qpi ? 4 : 1;
  case e_Addr: case e_Mode: return m_Spec.addr_lines;
  case e_Data: return m_Spec.data_lines;
  default:     return 1;
  }
}

static uint32_t linesMask(int lines)
{
  return lines == 4 ? 0xf : (lines == 2 ? 0x3 : 0x1);
}

// QSPI lines driven by the design
uint32_t SpiMem::designOe(SimPorts& io) const
{
  return m_IoOe >= 0 ? (uint32_t)io.get(m_IoOe) & 0xf : 0xf;
}

// bits on the input lines (IO0 is MOSI in SPI mode), the lines not driven by
// the design read 0
uint32_t SpiMem::input(SimPorts& io, int lines)
{
  if (quad()) return (uint32_t)io.get(m_IoO) & designOe(io) & linesMask(lines);
  return (uint32_t)io.get(m_Mosi) & 1;
}

// drives the output lines (IO1 is MISO in SPI mode, IO0-1 in dual mode)
void SpiMem::output(SimPorts& io, uint32_t v, int lines)
{
  if (quad()) {
    m_Drive  = lines == 1 ? 0x2 : linesMask(lines);
    m_DriveV = lines == 1 ? (v & 1) << 1 : v & m_Drive;
  } else {
    io.set(m_Miso, v & 1);
  }
}

// QSPI lines read by the design: its own outputs, or those of the memory (0 if
// neither drives)
void SpiMem::resolve(SimPorts& io)
{
  uint32_t oe = designOe(io);
  io.set(m_IoI, ((uint32_t)io.get(m_IoO) & oe) | (m_DriveV & ~oe & 0xf));
  if ((oe & m_Drive) && m_Selected && !m_Log.empty()) m_Log.back().conflict = true;
}

void SpiMem::cycle(SimPorts& io, bool clock_high)
{
  bool csn  = io.get(m_Csn) & 1;
  bool clk  = io.get(m_ClkP) & 1;
  bool rose = clk && !m_Clk;
  bool fell = !clk && m_Clk;
  m_Clk     = clk;
  if (csn) {
    if (m_Selected) end(io);
    m_Selected = false;
  } else {
    if (!m_Selected) {
      m_Selected = true;
      begin(io, clock_high);
    }
    if (rose) rise(io);
    if (fell) fall(io);
  }
  if (quad()) resolve(io);
}

void SpiMem::begin(SimPorts& io, bool clock_high)
{
  m_BeginTime  = io.time(clock_high);
  m_BeginCycle = io.cycle();
  m_Phase      = e_Cmd;
  m_Shift      = 0;
  m_Count      = 0;
  m_OutBits    = 0;
  m_ContNext   = false;
  m_QpiNext    = -1;
  if (m_Continuous) {
    // continuous read: starts with the address
    m_Cmd  = m_ContCmd;
    m_Spec = m_ContSpec;
    logTransaction(true, true);
    nextPhase();
  }
}

void SpiMem::end(SimPorts& io)
{
  m_Continuous = m_ContNext;
  if (m_QpiNext >= 0) m_Qpi = m_QpiNext == 1;
  // releases the lines
  if (quad()) m_Drive = m_DriveV = 0;
  else        io.set(m_Miso, 0);
}

// keeps the transactions from the first one at or after t, and the last one (it may be in progress)
void SpiMem::forget(uint64_t t)
{
  if (m_Log.empty()) return;
  auto   I = lower_bound(m_Log.begin(), m_Log.end(), t,
                         [](const t_spimem_tr& tr, uint64_t t) { return tr.time < t; });
  size_t k = min((size_t)(I - m_Log.begin()), m_Log.size() - 1);
  if (k == 0) return;
  keepFrom(m_Log, k);
  m_Forgotten += (int64_t)k;
}

void SpiMem::logTransaction(bool known, bool cont)
{
  t_spimem_tr tr;
  tr.time  = m_BeginTime;
  tr.cycle = m_BeginCycle;
  tr.cmd   = m_Cmd;
  tr.known = known;
  tr.cont  = cont;
  tr.qpi   = m_Qpi;
  tr.spec  = m_Spec;
  tr.addr  = 0;
  tr.bytes    = 0;
  tr.conflict = false;
  m_Log.push_back(tr);
}

void SpiMem::decodeCommand(uint8_t cmd)
{
  m_Cmd = cmd;
  t_spimem_cmd spec;
  bool known = command(cmd, spec);
  if (m_Qpi) {
    spec.addr_lines = 4;
    spec.data_lines = 4;
  }
  m_Spec = spec;
  logTransaction(known, false);
  if (!known) {
    m_Phase = e_Ignore;
    return;
  }
  if (spec.qpi >= 0) m_QpiNext = spec.qpi;
  if (spec.reset) {
    m_QpiNext  = 0;
    m_ContNext = false;
  }
  if (spec.continuous) {
    m_ContCmd  = cmd;
    m_ContSpec = spec;
  }
  m_RegIndex = 0;
  nextPhase();
}

// next phase with a non zero length
void SpiMem::nextPhase()
{
  m_Shift = 0;
  m_Count = 0;
  switch (m_Phase) {
  case e_Cmd:
    if (m_Spec.addr_bits > 0)    { m_Phase = e_Addr;  return; }
    // fallthrough
  case e_Addr:
    if (m_Spec.mode_clocks > 0)  { m_Phase = e_Mode;  return; }
    // fallthrough
  case e_Mode:
    if (m_Spec.dummy_clocks > 0) { m_Phase = e_Dummy; return; }
    // fallthrough
  case e_Dummy:
    m_Phase   = m_Spec.data == e_DataNone ? e_Ignore : e_Data;
    m_OutBits = 0;
    return;
  default:
    m_Phase = e_Ignore;
  }
}

// rising SPI clock: samples the inputs
void SpiMem::rise(SimPorts& io)
{
  int l = lines();
  switch (m_Phase) {
  case e_Cmd:
    m_Shift = (m_Shift << l) | input(io, l);
    m_Count += l;
    if (m_Count >= 8) decodeCommand((uint8_t)m_Shift);
    break;
  case e_Addr:
    m_Shift = (m_Shift << l) | input(io, l);
    m_Count += l;
    if (m_Count >= m_Spec.addr_bits) {
      m_Addr = m_Shift & 0xffffff;
      m_Log.back().addr = m_Addr;
      nextPhase();
    }
    break;
  case e_Mode:
    m_Shift = (m_Shift << l) | input(io, l);
    if (++m_Count >= m_Spec.mode_clocks) {
      m_ContNext = m_Spec.continuous && (m_Shift & 0x30) == 0x20; // M5-4 = 10
      nextPhase();
    }
    break;
  case e_Dummy:
    if (++m_Count >= m_Spec.dummy_clocks) nextPhase();
    break;
  case e_Data:
    if (m_Spec.data != e_DataWrite) break;
    m_Shift = (m_Shift << l) | input(io, l);
    m_Count += l;
    if (m_Count >= 8) {
      m_Mem[m_Addr % m_Mem.size()] = (uint8_t)m_Shift;
      m_Addr  = (m_Addr + 1) & 0xffffff;
      m_Shift = 0;
      m_Count = 0;
      ++m_Log.back().bytes;
    }
    break;
  default:
    break;
  }
}

// falling SPI clock: outputs the next bits
void SpiMem::fall(SimPorts& io)
{
  if (m_Phase != e_Data || (m_Spec.data != e_DataRead && m_Spec.data != e_DataReg)) return;
  int l = lines();
  if (m_OutBits == 0) {
    if (m_Spec.data == e_DataRead) {
      m_Out  = m_Mem[m_Addr % m_Mem.size()];
      m_Addr = (m_Addr + 1) & 0xffffff;
    } else {
      m_Out  = regByte(m_Cmd, m_RegIndex++);
    }
    m_OutBits = 8;
    ++m_Log.back().bytes;
  }
  m_OutBits -= l;
  output(io, (m_Out >> m_OutBits) & ((1u << l) - 1), l);
}

// -----------------------------------------------------------------------------

// transactions of a SPI memory
class PeriphSpiMem : public Peripheral
{
public:
  PeriphSpiMem(const SpiMem& mem) : m_Mem(mem) {}
  string name() const override { return m_Mem.name(); }
  void   decode() override { m_Follow = true; }
  void   refresh() override {} // transactions are recorded by the device
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;

private:
  const SpiMem& m_Mem;
  int           m_Sel    = 0;
  int           m_Top    = 0;
  int           m_PageH  = 1;
  bool          m_Follow = true; // selects the transaction at the cursor
  int64_t       m_Forgotten = 0; // forgotten transactions, at the last sync

  int  atCursor(PeriphHost& host) const;
  void sync();
};

Peripheral *SpiMem::view()
{
  return new PeriphSpiMem(*this);
}

// last transaction started at or before the cursor, -1 if none
int PeriphSpiMem::atCursor(PeriphHost& host) const
{
  const auto& log = m_Mem.log();
  auto I = upper_bound(log.begin(), log.end(), host.cursor(),
                       [](uint64_t t, const t_spimem_tr& tr) { return t < tr.time; });
  return (int)(I - log.begin()) - 1;
}

// keeps the selection on its transaction when older ones are forgotten
void PeriphSpiMem::sync()
{
  int d = (int)(m_Mem.forgotten() - m_Forgotten);
  m_Forgotten = m_Mem.forgotten();
  m_Sel = max(0, m_Sel - d);
  m_Top = max(0, m_Top - d);
}

string PeriphSpiMem::info(PeriphHost& host)
{
  int c = atCursor(host);
  return m_Mem.name() + " " + m_Mem.pins() + " │ " + to_string(m_Mem.forgotten() + (int64_t)m_Mem.log().size()) + " transactions"
       + (c >= 0 ? " │ #" + to_string(m_Mem.forgotten() + c) + " at the cursor" : "");
}

string PeriphSpiMem::help() const
{
  return "↑↓ transaction  PgUp/Dn page  Home/End first/last  ⏎ go to";
}

bool PeriphSpiMem::key(int k, PeriphHost& host)
{
  sync();
  int n = (int)m_Mem.log().size();
  if (n == 0) return false;
  switch (k) {
  case K_Up:   case 'k': m_Sel = max(0, m_Sel - 1); break;
  case K_Down: case 'j': m_Sel = min(n - 1, m_Sel + 1); break;
  case K_PgUp: m_Sel = max(0, m_Sel - max(1, m_PageH - 1)); break;
  case K_PgDn: m_Sel = min(n - 1, m_Sel + max(1, m_PageH - 1)); break;
  case K_Home: case 'g': m_Sel = 0; break;
  case K_End:  case 'G': m_Sel = n - 1; break;
  case K_Enter: host.moveCursor(m_Mem.log()[m_Sel].time); break;
  default: return false;
  }
  m_Follow = false;
  return true;
}

void PeriphSpiMem::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  sync();
  const auto& log = m_Mem.log();
  int n   = (int)log.size();
  int cur = atCursor(host);
  if (m_Follow && cur >= 0) m_Sel = cur;
  m_Sel   = max(0, min(m_Sel, n - 1));
  // header
  char buf[160];
  snprintf(buf, sizeof(buf), " %7s %10s  %-3s %-4s %-26s %8s  %6s  %s", "#", "cycle", "cmd", "mode", "command", "address", "bytes", "data");
  scr.put(0, y0, buf, c_DimFg, -1, A_Bold);
  if (n == 0) {
    scr.put(2, y0 + 2, "no transaction", c_DimFg, -1);
    return;
  }
  int h   = max(1, y1 - y0 - 1);
  m_PageH = h;
  if (m_Sel < m_Top) m_Top = m_Sel;
  if (m_Sel >= m_Top + h) m_Top = m_Sel - h + 1;
  m_Top = max(0, min(m_Top, max(0, n - h)));
  const vector<uint8_t>& mem = m_Mem.memory();
  for (int r = 0; r < h && m_Top + r < n; ++r) {
    int i = m_Top + r, y = y0 + 1 + r;
    const t_spimem_tr& tr = log[i];
    bool    sel = i == m_Sel;
    int16_t bg  = sel ? c_SelBg : -1;
    if (sel) scr.fill(0, scr.w, y, ' ', -1, bg);
    string label = tr.known ? (string(tr.spec.label) + (tr.cont ? " (continuous)" : "")) : "unknown";
    if (tr.conflict) label += " (bus conflict)";
    string addr  = tr.spec.addr_bits > 0 ? "0x" : "";
    if (tr.spec.addr_bits > 0) {
      char a[16];
      snprintf(a, sizeof(a), "%06x", tr.addr);
      addr += a;
    }
    snprintf(buf, sizeof(buf), " %7lld %10d  %02x  %-4s %-26s %8s  %6d  ", (long long)(m_Mem.forgotten() + i), tr.cycle, tr.cmd,
             tr.qpi ? "QPI" : "", label.c_str(), addr.c_str(), tr.bytes);
    int x = scr.put(0, y, buf, tr.known && !tr.conflict ? 252 : c_ErrorFg, bg);
    // first bytes of the memory at the address (current content)
    if (tr.spec.data == e_DataRead || tr.spec.data == e_DataWrite) {
      string data;
      for (int b = 0; b < min(tr.bytes, 16); ++b) {
        char d[4];
        snprintf(d, sizeof(d), "%02x ", mem[(tr.addr + b) % mem.size()]);
        data += d;
      }
      if (tr.bytes > 16) data += "…";
      scr.put(x, y, data, c_DimFg, bg, 0, scr.w);
    }
    if (i == cur) scr.put(0, y, "▶", c_CursorFg, bg, A_Bold);
  }
}

// LLM assisted <end>
