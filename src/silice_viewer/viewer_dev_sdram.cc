// @sylefeb, SDRAM simulated with the design, for silixel_silice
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

// The SDRAM is the model of the Silice verilator framework (sdr_sdram, GPLv3,
// Frederic Requin), built when SILIXEL_SDRAM is on (see src/sdr_sdram/README.md).
// This file drives the model, and decodes the commands on the pins to log the
// accesses of the view.

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cctype>

#include "viewer_periph.h"
#include "viewer_style.h"
#include "sdr_sdram.h"

// LLM assisted <start>

// geometry of the model, as in the Silice verilator framework
const int c_SdramRowBits = 13;
const int c_SdramColBits = 10;

// word read or written
typedef struct {
  uint64_t time;
  uint32_t addr;     // byte address of the word
  uint8_t  write;
  uint8_t  mask;     // accessed byte lanes
  uint8_t  old[8];   // writes: bytes before the write
} t_sdram_access;

// burst of a read or write command
typedef struct {
  uint64_t time;     // trace time of the first word
  int      cycle;
  bool     write;
  int      bank, row, col;
  uint32_t addr;     // byte address of the command column
  int      first;    // first word in the access log
  int      words;
} t_sdram_burst;

// SDRAM, with the pins of the Silice verilator board (sdram_cs ... active low)
// or of the ULX3S (sdram_csn ...), and a split data bus (sdram_dq_o/_i/_en)
class Sdram : public SimDevice
{
public:
  Sdram(const string& load) : m_Load(load) {}
  string name() const override { return "SDRAM"; }
  bool   bind(SimPorts& io) override;
  void   cycle(SimPorts& io, bool clock_high) override;
  Peripheral *view() override;
  uint64_t historyBytes() const override;
  void     forget(uint64_t t) override;

  const vector<t_sdram_access>& accesses() const { return m_Access; }
  const vector<t_sdram_burst>&  bursts()   const { return m_Bursts; }
  uint8_t  byte(uint32_t addr) const { return m_Model->read_byte(addr); }
  uint32_t size()     const { return m_Model->mem_size; }
  int      width()    const { return 8 << m_BusLog2; }
  int      casLatency() const { return m_CL; }
  int      burstLength() const { return m_BL; }
  bool     singleWrites() const { return m_BLW == 1 && m_BL != 1; }
  int      mismatches() const { return m_Mismatches; }
  int      forgets()    const { return m_Forgets; }

private:
  typedef struct {
    int  edges;   // rising edges before it applies
    bool start;   // starts a read burst, or else stops it
    bool all;     // stop: all banks
    int  bank, col;
  } t_pending;

  string   m_Load;
  unique_ptr<SimulSDRAM> m_Model;
  int      m_BusLog2 = 1;
  vluint64_t m_Dq    = 0;  // data driven by the model
  // ports
  int      m_Clk = -1, m_Cs = -1, m_Ras = -1, m_Cas = -1, m_We = -1;
  int      m_Ba  = -1, m_A  = -1, m_Dqm = -1;
  int      m_DqO = -1, m_DqI = -1, m_DqEn = -1;
  // decoder
  bool     m_PrevClk  = false;
  // (the model ignores the commands that do not apply to the state of the banks,
  //  and the reads while CL is 0, or the bursts while the burst length is 0)
  int      m_CL       = 0;     // CAS latency, 0 before the mode register is loaded
  int      m_BL       = 0;     // burst length of the reads
  int      m_BLW      = 0;     // burst length of the writes
  int      m_Rows[4]  = {0, 0, 0, 0};
  bool     m_Open[4]  = {true, true, true, true}; // row activated (all at power up)
  bool     m_AutoPre[4] = {false, false, false, false}; // precharge at the end of the burst
  int      m_Bank     = 0;     // bank of the last burst
  uint8_t  m_PrevDqm  = 0;
  vector<t_pending> m_Pending;
  bool     m_Active   = false; // burst in progress (the last of m_Bursts)
  int      m_Len      = 1;     // words of the burst
  int      m_Index    = 0;     // next word
  int      m_Mismatches = 0;
  vector<t_sdram_access> m_Access;
  vector<t_sdram_burst>  m_Bursts;
  int      m_Forgets  = 0;     // calls of forget that dropped bursts

  uint32_t address(int bank, int row, int col) const;
  void     start(SimPorts& io, bool clock_high, bool write, int bank, int col);
  bool     decode(SimPorts& io, bool clock_high, uint8_t dqm);
};

// -----------------------------------------------------------------------------

bool Sdram::bind(SimPorts& io)
{
  m_Cs   = io.find({"sdram_cs",  "sdram_csn"}, 1);
  m_Ras  = io.find({"sdram_ras", "sdram_rasn"}, 1);
  m_Cas  = io.find({"sdram_cas", "sdram_casn"}, 1);
  m_We   = io.find({"sdram_we",  "sdram_wen"}, 1);
  m_Ba   = io.find({"sdram_ba"});
  m_A    = io.find({"sdram_a"});
  m_DqO  = io.find({"sdram_dq_o", "inout_sdram_dq_o"});
  if (m_Cs < 0 || m_Ras < 0 || m_Cas < 0 || m_We < 0 || m_Ba < 0 || m_A < 0 || m_DqO < 0) return false;
  int w  = io.width(m_DqO);
  if (w != 8 && w != 16 && w != 32 && w != 64) {
    fprintf(stderr, "<warning> SDRAM: sdram_dq_o has %d bits (8, 16, 32 or 64 expected), ignored\n", w);
    return false;
  }
  m_DqI  = io.find({"sdram_dq_i", "inout_sdram_dq_i"}, w);
  if (m_DqI < 0) return false;
  // output enable: one bit, or one per data bit (Silice split inouts)
  m_DqEn = io.find({"sdram_dq_en", "sdram_dq_oe", "inout_sdram_dq_oe"});
  m_Clk  = io.find({"sdram_clock", "sdram_clk"}, 1);
  m_Dqm  = io.find({"sdram_dqm"});
  // model
  m_BusLog2 = w == 8 ? 0 : w == 16 ? 1 : w == 32 ? 2 : 3;
  vluint8_t flags = w == 8 ? FLAG_DATA_WIDTH_8 : w == 16 ? FLAG_DATA_WIDTH_16
                  : w == 32 ? FLAG_DATA_WIDTH_32 : FLAG_DATA_WIDTH_64;
  m_Model.reset(new SimulSDRAM(c_SdramRowBits, c_SdramColBits, flags, NULL));
  if (!m_Load.empty()) {
    // the model loads whole rows, at the start of the row of the address
    string path, err;
    size_t offset;
    uint32_t row_size = 1u << (c_SdramColBits + m_BusLog2);
    FILE  *f = NULL;
    if (!parseLoadSpec(m_Load, path, offset, err)) {
    } else if (offset % row_size != 0) {
      char s[64];
      snprintf(s, sizeof(s), "the offset is not a multiple of the row size (0x%x)", row_size);
      err = s;
    } else if ((f = fopen(path.c_str(), "rb")) == NULL) {
      err = "cannot open '" + path + "'";
    }
    if (f == NULL) {
      fprintf(stderr, "<error> --sdram: %s\n", err.c_str());
      exit(1);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    if (n <= 0 || offset + (size_t)n > size()) {
      fprintf(stderr, "<error> --sdram: '%s' is empty or does not fit at 0x%zx\n", path.c_str(), offset);
      exit(1);
    }
    m_Model->load(path.c_str(), (vluint32_t)n, (vluint32_t)offset);
  }
  return true;
}

// byte address of a word, contiguous banks
uint32_t Sdram::address(int bank, int row, int col) const
{
  return (uint32_t)((bank << (c_SdramRowBits + c_SdramColBits)) | (row << c_SdramColBits) | col) << m_BusLog2;
}

// starts a burst (ends the current one)
void Sdram::start(SimPorts& io, bool clock_high, bool write, int bank, int col)
{
  int len  = write ? m_BLW : m_BL;
  m_Bank   = bank;
  m_Active = len > 0;
  if (!m_Active) return;
  t_sdram_burst b;
  b.time  = io.time(clock_high);
  b.cycle = io.cycle();
  b.write = write;
  b.bank  = bank;
  b.row   = m_Rows[bank];
  b.col   = col;
  b.addr  = address(bank, b.row, col);
  b.first = (int)m_Access.size();
  b.words = 0;
  m_Bursts.push_back(b);
  m_Len    = len;
  m_Index  = 0;
}

// decodes a rising edge of the SDRAM clock, before the model applies it;
// returns true if a word is read at this edge
bool Sdram::decode(SimPorts& io, bool clock_high, uint8_t dqm)
{
  bool cs_n  = io.get(m_Cs) & 1;
  int  cmd   = cs_n ? 7 : (int)(((io.get(m_Ras) & 1) << 2) | ((io.get(m_Cas) & 1) << 1) | (io.get(m_We) & 1));
  int  bank  = (int)(io.get(m_Ba) & 3);
  int  a     = (int)io.get(m_A);
  bool a10   = (a >> 10) & 1;
  int  col   = a & ((1 << c_SdramColBits) - 1);
  uint8_t read_dqm = m_PrevDqm; // read data is masked by DQM of the previous edge
  m_PrevDqm  = dqm;
  // command
  bool   write_ends = false; // ends a write burst
  bool   write      = false; // starts a write burst
  size_t pending    = m_Pending.size(); // queued before this edge
  switch (cmd) {
  case 0: { // load mode register
    int cl = (a >> 4) & 7, bl = a & 7;
    m_CL  = (cl == 2 || cl == 3) ? cl : 0;
    m_BL  = bl == 7 ? (1 << c_SdramColBits) : (bl <= 3 ? 1 << bl : 0);
    m_BLW = ((a >> 9) & 1) ? 1 : m_BL;
    break; }
  case 2: // precharge
    if (a10) {
      if (m_AutoPre[0] || m_AutoPre[1] || m_AutoPre[2] || m_AutoPre[3]) break;
      for (int i = 0; i < 4; ++i) m_Open[i] = false;
    } else {
      if (m_AutoPre[bank]) break;
      m_Open[bank] = false;
    }
    write_ends = a10 || m_Bank == bank;
    if (m_CL > 0) m_Pending.push_back({m_CL, false, a10, bank, 0});
    break;
  case 3: // activate
    if (m_Open[bank]) break;
    m_Open[bank] = true;
    m_Rows[bank] = a & ((1 << c_SdramRowBits) - 1);
    break;
  case 4: // write
    if (!m_Open[bank]) break;
    m_AutoPre[bank] = a10;
    write = true;
    break;
  case 5: // read
    if (!m_Open[bank]) break;
    m_AutoPre[bank] = a10;
    if (m_CL > 0) m_Pending.push_back({m_CL, true, false, bank, col});
    break;
  case 6: // burst stop
    if (m_AutoPre[bank]) break;
    write_ends = true;
    if (m_CL > 0) m_Pending.push_back({m_CL, false, true, 0, 0});
    break;
  default:
    break;
  }
  if (write_ends && m_Active && m_Bursts.back().write) m_Active = false;
  // read side commands, CL edges after their command (replaced by a write)
  for (size_t i = 0; i < pending; ++i) {
    t_pending& p = m_Pending[i];
    if (--p.edges > 0 || write) continue;
    if (p.start) {
      start(io, clock_high, false, p.bank, p.col);
    } else if (m_Active && !m_Bursts.back().write && (p.all || p.bank == m_Bank)) {
      m_Active = false;
    }
  }
  m_Pending.erase(remove_if(m_Pending.begin(), m_Pending.end(),
                            [](const t_pending& p) { return p.edges <= 0; }), m_Pending.end());
  if (write) start(io, clock_high, true, bank, col);
  if (!m_Active) return false;
  // word of the burst (sequential, wraps in the burst)
  t_sdram_burst& b = m_Bursts.back();
  int c   = (b.col & ~(m_Len - 1)) | ((b.col + m_Index) & (m_Len - 1));
  int lanes = 1 << m_BusLog2;
  t_sdram_access acc;
  acc.time  = io.time(clock_high);
  acc.addr  = address(b.bank, b.row, c);
  acc.write = b.write;
  acc.mask  = (uint8_t)(~(b.write ? dqm : read_dqm) & ((1u << lanes) - 1));
  for (int l = 0; l < 8; ++l) {
    acc.old[l] = (b.write && l < lanes) ? byte(acc.addr + l) : 0;
  }
  m_Access.push_back(acc);
  ++b.words;
  if (++m_Index >= m_Len) {
    m_Active = false;
    if (m_AutoPre[b.bank]) {
      m_AutoPre[b.bank] = false;
      m_Open[b.bank]    = false;
    }
  }
  return !b.write;
}

void Sdram::cycle(SimPorts& io, bool clock_high)
{
  bool       clk  = m_Clk >= 0 ? (io.get(m_Clk) & 1) : clock_high;
  uint8_t    dqm  = m_Dqm >= 0 ? (uint8_t)io.get(m_Dqm) : 0;
  vluint64_t dq_o = io.get(m_DqO);
  bool       read = false;
  if (clk && !m_PrevClk) read = decode(io, clock_high, dqm);
  m_PrevClk = clk;
  m_Model->eval(io.time(clock_high), clk, 1,
                io.get(m_Cs) & 1, io.get(m_Ras) & 1, io.get(m_Cas) & 1, io.get(m_We) & 1,
                (vluint8_t)io.get(m_Ba), (vluint16_t)io.get(m_A),
                dqm, dq_o, m_Dq);
  if (read) {
    // checks the decoder: the model drives the bytes at the decoded address
    const t_sdram_access& acc = m_Access.back();
    for (int l = 0; l < (1 << m_BusLog2); ++l) {
      if (((acc.mask >> l) & 1) && (uint8_t)(m_Dq >> (l * 8)) != byte(acc.addr + l)) {
        ++m_Mismatches;
        break;
      }
    }
  }
  bool en = m_DqEn >= 0 && io.get(m_DqEn) != 0;
  io.set(m_DqI, en ? dq_o : m_Dq);
}

uint64_t Sdram::historyBytes() const
{
  return m_Access.capacity() * sizeof(t_sdram_access) + m_Bursts.capacity() * sizeof(t_sdram_burst);
}

// keeps the bursts from the first one at or after t, and the last one (it may be in progress)
void Sdram::forget(uint64_t t)
{
  if (m_Bursts.empty()) return;
  auto   I = lower_bound(m_Bursts.begin(), m_Bursts.end(), t,
                         [](const t_sdram_burst& b, uint64_t t) { return b.time < t; });
  size_t k = min((size_t)(I - m_Bursts.begin()), m_Bursts.size() - 1);
  if (k == 0) return;
  int first = m_Bursts[k].first;
  keepFrom(m_Bursts, k);
  keepFrom(m_Access, (size_t)first);
  for (auto& b : m_Bursts) b.first -= first;
  ++m_Forgets;
}

void createSdram(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  _created.push_back(unique_ptr<SimDevice>(new Sdram(opts.sdram)));
}

// -----------------------------------------------------------------------------

// hex view of the SDRAM at the cursor: written bytes in yellow, read bytes in green
// (bright: burst at the cursor, dim: before)
class PeriphSdram : public Peripheral
{
public:
  PeriphSdram(const Sdram& mem) : m_Mem(mem) {}
  string name() const override { return "SDRAM"; }
  void   decode() override {}
  void   refresh() override {} // accesses are recorded by the device
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;
  bool   modal() const override { return m_Prompt; }

private:
  const Sdram& m_Mem;
  int64_t      m_Top    = 0;     // first row (16 bytes)
  int          m_PageH  = 1;
  bool         m_Follow = true;  // shows the burst at the cursor
  bool         m_Prompt = false; // typing an address
  string       m_Typed;
  // bytes of the rows on screen, at the cursor
  uint64_t     m_CacheCursor = UINT64_MAX;
  int64_t      m_CacheTop    = -1;
  int          m_CacheRows   = -1;
  size_t       m_CacheLog    = SIZE_MAX;
  int          m_CacheForgets = -1;
  vector<uint8_t> m_Values;
  vector<int>     m_Last;        // last access at or before the cursor, -1 if none

  int64_t rows() const { return (int64_t)m_Mem.size() / 16; }
  int  atCursor(PeriphHost& host) const;
  void update(uint64_t cursor, int nrows);
  void scrollTo(int64_t row);
};

Peripheral *Sdram::view()
{
  return new PeriphSdram(*this);
}

// last burst started at or before the cursor, -1 if none
int PeriphSdram::atCursor(PeriphHost& host) const
{
  const auto& bs = m_Mem.bursts();
  auto I = upper_bound(bs.begin(), bs.end(), host.cursor(),
                       [](uint64_t t, const t_sdram_burst& b) { return t < b.time; });
  return (int)(I - bs.begin()) - 1;
}

// values and last accesses of the rows [m_Top, m_Top + nrows): one pass over the
// log, writes after the cursor are undone (the earliest one gives the value)
void PeriphSdram::update(uint64_t cursor, int nrows)
{
  const auto& log = m_Mem.accesses();
  if (cursor == m_CacheCursor && m_Top == m_CacheTop && nrows == m_CacheRows && log.size() == m_CacheLog
      && m_Mem.forgets() == m_CacheForgets) return;
  m_CacheCursor = cursor;
  m_CacheForgets = m_Mem.forgets();
  m_CacheTop    = m_Top;
  m_CacheRows   = nrows;
  m_CacheLog    = log.size();
  uint32_t a0 = (uint32_t)(m_Top * 16);
  uint32_t n  = (uint32_t)min<int64_t>((int64_t)nrows * 16, (int64_t)m_Mem.size() - a0);
  m_Values.resize(n);
  m_Last.assign(n, -1);
  for (uint32_t i = 0; i < n; ++i) m_Values[i] = m_Mem.byte(a0 + i);
  int lanes = m_Mem.width() / 8;
  for (int i = (int)log.size() - 1; i >= 0; --i) {
    const t_sdram_access& acc = log[i];
    if (acc.addr + lanes <= a0 || acc.addr >= a0 + n) continue;
    for (int l = 0; l < lanes; ++l) {
      uint32_t b = acc.addr + l - a0;
      if (!((acc.mask >> l) & 1) || b >= n) continue;
      if (acc.time > cursor) {
        if (acc.write) m_Values[b] = acc.old[l];
      } else if (m_Last[b] < 0) {
        m_Last[b] = i;
      }
    }
  }
}

void PeriphSdram::scrollTo(int64_t row)
{
  m_Top = max<int64_t>(0, min(row, rows() - m_PageH));
}

string PeriphSdram::info(PeriphHost& host)
{
  char buf[160];
  string s = "SDRAM " + to_string(m_Mem.width()) + " bits " + to_string(m_Mem.size() >> 20) + "MB │ ";
  if (m_Mem.casLatency() > 0) {
    snprintf(buf, sizeof(buf), "CL%d BL%d%s │ ", m_Mem.casLatency(), m_Mem.burstLength(),
             m_Mem.singleWrites() ? " (single writes)" : "");
    s += buf;
  } else {
    s += "mode register not loaded │ ";
  }
  s += to_string(m_Mem.bursts().size()) + " bursts";
  int c = atCursor(host);
  if (c >= 0) {
    const t_sdram_burst& b = m_Mem.bursts()[c];
    snprintf(buf, sizeof(buf), " │ %s 0x%08x ×%d at the cursor", b.write ? "write" : "read", b.addr, b.words);
    s += buf;
  }
  if (m_Mem.mismatches() > 0) {
    s += " │ " + to_string(m_Mem.mismatches()) + " read words differ from the decoder";
  }
  return s;
}

string PeriphSdram::help() const
{
  if (m_Prompt) return "address: 0x" + m_Typed + "_  ⏎ go  q cancel";
  return "↑↓ PgUp/Dn Home/End scroll  ←→ previous/next burst  a address  f follow the cursor";
}

bool PeriphSdram::key(int k, PeriphHost& host)
{
  if (m_Prompt) {
    if (k < 128 && isxdigit(k) && m_Typed.size() < 8) {
      m_Typed += (char)tolower(k);
    } else if (k == K_Backspace && !m_Typed.empty()) {
      m_Typed.pop_back();
    } else if (k == K_Enter) {
      m_Prompt = false;
      if (!m_Typed.empty()) {
        uint64_t a = strtoull(m_Typed.c_str(), NULL, 16);
        m_Follow = false;
        scrollTo((int64_t)(min<uint64_t>(a, m_Mem.size() - 1) / 16));
      }
    } else if (k == 'q' || k == 'Q' || k == 3) {
      m_Prompt = false;
    }
    return true;
  }
  const auto& bs = m_Mem.bursts();
  int c = atCursor(host);
  switch (k) {
  case K_Up:   case 'k': scrollTo(m_Top - 1); break;
  case K_Down: case 'j': scrollTo(m_Top + 1); break;
  case K_PgUp: scrollTo(m_Top - max(1, m_PageH - 1)); break;
  case K_PgDn: scrollTo(m_Top + max(1, m_PageH - 1)); break;
  case K_Home: scrollTo(0); break;
  case K_End:  scrollTo(rows()); break;
  case K_Left:
    if (c >= 0 && bs[c].time == host.cursor()) --c;
    if (c >= 0) host.moveCursor(bs[c].time);
    m_Follow = true;
    return true;
  case K_Right:
    if (c + 1 < (int)bs.size()) host.moveCursor(bs[c + 1].time);
    m_Follow = true;
    return true;
  case 'f': m_Follow = true; return true;
  case 'a': m_Prompt = true; m_Typed.clear(); return true;
  default: return false;
  }
  m_Follow = false;
  return true;
}

void PeriphSdram::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  // columns: address, 16 bytes (two groups of 8), characters
  const int xh = 12, xa = xh + 16 * 3 + 2;
  char buf[32];
  scr.put(0, y0, "  address", c_DimFg, -1, A_Bold);
  for (int i = 0; i < 16; ++i) {
    snprintf(buf, sizeof(buf), "%02x", i);
    scr.put(xh + i * 3 + (i >= 8 ? 1 : 0), y0, buf, c_DimFg, -1, A_Bold);
  }
  int h   = max(1, y1 - y0 - 1);
  m_PageH = h;
  int c   = atCursor(host);
  const auto& bs = m_Mem.bursts();
  // follows the burst at the cursor: kept in view, a third down the page when moved
  if (m_Follow && c >= 0) {
    int64_t r = bs[c].addr / 16;
    if (r < m_Top || r >= m_Top + h) scrollTo(r - h / 3);
  }
  scrollTo(m_Top);
  update(host.cursor(), h);
  int bfirst = c >= 0 ? bs[c].first : 0;
  int bend   = c >= 0 ? bs[c].first + bs[c].words : 0;
  for (int r = 0; r < h && m_Top + r < rows(); ++r) {
    int      y  = y0 + 1 + r;
    uint32_t a0 = (uint32_t)((m_Top + r) * 16);
    snprintf(buf, sizeof(buf), "  %08x", a0);
    scr.put(0, y, buf, c_DimFg, -1);
    for (int i = 0; i < 16; ++i) {
      int      b    = r * 16 + i;
      if (b >= (int)m_Values.size()) break;
      uint8_t  v    = m_Values[b];
      int      last = m_Last[b];
      int16_t  fg   = 252;
      if (last >= 0) {
        bool w      = m_Mem.accesses()[last].write;
        bool bright = last >= bfirst && last < bend;
        fg = w ? (bright ? c_MemWriteFg : c_MemWriteDimFg) : (bright ? c_MemReadFg : c_MemReadDimFg);
      }
      uint8_t attr = (last >= bfirst && last < bend) ? A_Bold : 0;
      snprintf(buf, sizeof(buf), "%02x", v);
      scr.put(xh + i * 3 + (i >= 8 ? 1 : 0), y, buf, fg, -1, attr);
      char ch[2] = {(char)(v >= 0x20 && v < 0x7f ? v : '.'), 0};
      scr.put(xa + i, y, ch, last >= 0 ? fg : c_DimFg, -1, attr);
    }
    if (c >= 0 && bs[c].addr / 16 == a0 / 16) scr.put(0, y, "▶", c_CursorFg, -1, A_Bold);
  }
}

// LLM assisted <end>
