// @sylefeb, SPI mode SD card simulated with the design, for silixel_silice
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
#include <cstring>
#include <algorithm>
#include <array>
#include <unordered_map>

#include "viewer_periph.h"
#include "viewer_style.h"

// LLM assisted <start>

#ifdef _WIN32
#define sd_fseek64 _fseeki64
#define sd_ftell64 _ftelli64
#else
#define sd_fseek64 fseeko
#define sd_ftell64 ftello
#endif

// -----------------------------------------------------------------------------

// command received by the card
typedef struct {
  uint64_t        time;     // trace time of the start bit
  int             cycle;
  uint8_t         cmd;      // command index
  bool            app;      // application command (after CMD55)
  bool            known;
  uint32_t        arg;
  uint8_t         r1;
  bool            block;    // read or write of a sector
  bool            write;
  int             bytes;    // data bytes transferred
  bool            done;     // sector read entirely, or write accepted
  vector<uint8_t> data;     // the sector as transferred (512 bytes if block)
} t_sdcard_tr;

// SD card in SPI mode (SDHC: sector addresses), SPI mode 0: MOSI sampled on the
// rising edges of the clock, MISO output on the falling edges
// reads come from the image file, writes are kept in memory
class SdCard : public SimDevice
{
public:
  SdCard(FILE *image, const string& path, uint32_t sectors)
    : m_Image(image), m_Path(path), m_Sectors(sectors) {}
  ~SdCard() { if (m_Image != NULL) fclose(m_Image); }
  string name() const override { return "sdcard"; }
  bool   bind(SimPorts& io) override;
  void   cycle(SimPorts& io, bool clock_high) override;
  Peripheral *view() override;
  uint64_t historyBytes() const override
  { return m_Log.capacity() * sizeof(t_sdcard_tr) + m_DataBytes + m_Written.size() * (512 + 32); }
  void     forget(uint64_t t) override;

  const vector<t_sdcard_tr>& log() const { return m_Log; }
  // commands forgotten before log()[0]
  int64_t  forgotten() const { return m_Forgotten; }
  uint32_t sectors()   const { return m_Sectors; }
  string   image()     const { return m_Path.empty() ? "blank" : m_Path; }

private:
  // what the card receives after a command
  typedef enum { e_RecvNone, e_RecvToken, e_RecvData, e_RecvCrc } e_recv;

  FILE    *m_Image;
  string   m_Path;
  uint32_t m_Sectors;
  unordered_map<uint32_t, array<uint8_t, 512> > m_Written;
  // ports
  int      m_Clk = -1, m_Csn = -1, m_Mosi = -1, m_Miso = -1;
  // pins
  bool     m_PrevClk  = false;
  bool     m_Selected = false;
  bool     m_MisoV    = true;
  // card
  bool     m_Idle     = true;  // until ACMD41
  bool     m_App      = false; // after CMD55
  // host -> card
  uint32_t m_InShift  = 0;
  int      m_InBits   = 0;
  uint8_t  m_Cmd[6];
  int      m_CmdLen   = 0;
  uint64_t m_CmdTime  = 0;
  int      m_CmdCycle = 0;
  e_recv   m_Recv     = e_RecvNone;
  uint32_t m_RecvSector = 0;
  int      m_RecvLen  = 0;
  // card -> host, a bit stream
  vector<uint8_t> m_Out;
  size_t   m_OutPos   = 0;     // bits
  int      m_OutData  = -1;    // byte of m_Out where the sector starts, -1 if none
  // log
  vector<t_sdcard_tr> m_Log;
  int64_t  m_Forgotten = 0;
  int64_t  m_Active    = -1;   // command being transferred (absolute index), -1 if none
  uint64_t m_DataBytes = 0;

  t_sdcard_tr *active();
  void readSector(uint32_t s, uint8_t *_dst);
  void answer(const uint8_t *bytes, int len);
  void exec();
  void rise(SimPorts& io, bool clock_high);
  void fall();
};

bool SdCard::bind(SimPorts& io)
{
  m_Clk  = io.find({"sd_clk", "sd_sck"}, 1);
  m_Csn  = io.find({"sd_csn", "sd_cs_n", "sd_cs"}, 1);
  m_Mosi = io.find({"sd_mosi", "sd_di"}, 1);
  m_Miso = io.find({"sd_miso", "sd_do"}, 1);
  if (m_Clk < 0 || m_Csn < 0 || m_Mosi < 0 || m_Miso < 0) return false;
  io.set(m_Miso, 1);
  return true;
}

t_sdcard_tr *SdCard::active()
{
  int64_t i = m_Active - m_Forgotten;
  return (m_Active >= 0 && i >= 0 && i < (int64_t)m_Log.size()) ? &m_Log[i] : NULL;
}

void SdCard::readSector(uint32_t s, uint8_t *_dst)
{
  auto W = m_Written.find(s);
  if (W != m_Written.end()) {
    memcpy(_dst, W->second.data(), 512);
    return;
  }
  memset(_dst, 0, 512);
  if (m_Image != NULL && sd_fseek64(m_Image, (int64_t)s * 512, SEEK_SET) == 0) {
    size_t n = fread(_dst, 1, 512, m_Image);
    (void)n; // zeros past the end of the file
  }
}

static uint16_t crc16(const uint8_t *data, int len)
{
  uint16_t crc = 0;
  for (int i = 0; i < len; ++i) {
    crc ^= (uint16_t)data[i] << 8;
    for (int b = 0; b < 8; ++b) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

// queues an answer, after an idle byte: a card answers one byte or more after a
// command (Ncr), and the host hunts for the start bit
void SdCard::answer(const uint8_t *bytes, int len)
{
  m_Out.assign(1, 0xff);
  m_Out.insert(m_Out.end(), bytes, bytes + len);
  m_OutPos  = 0;
  m_OutData = -1;
}

void SdCard::exec()
{
  uint8_t  cmd = m_Cmd[0] & 0x3f;
  uint32_t arg = ((uint32_t)m_Cmd[1] << 24) | ((uint32_t)m_Cmd[2] << 16) | ((uint32_t)m_Cmd[3] << 8) | m_Cmd[4];
  t_sdcard_tr tr;
  tr.time   = m_CmdTime;
  tr.cycle  = m_CmdCycle;
  tr.cmd    = cmd;
  tr.app    = m_App;
  tr.known  = true;
  tr.arg    = arg;
  tr.block  = false;
  tr.write  = false;
  tr.bytes  = 0;
  tr.done   = false;
  m_App     = false;
  uint8_t r1 = m_Idle ? 0x01 : 0x00;
  switch (cmd) {
  case 0:  // GO_IDLE_STATE
    m_Idle = true;
    r1     = 0x01;
    answer(&r1, 1);
    break;
  case 8: { // SEND_IF_COND: R7 echoes the voltage and the check pattern
    uint8_t r7[5] = {r1, 0x00, 0x00, (uint8_t)((arg >> 8) & 0xf), (uint8_t)arg};
    answer(r7, 5);
    } break;
  case 55: // APP_CMD
    m_App = true;
    answer(&r1, 1);
    break;
  case 41: // (ACMD41) SD_SEND_OP_COND: the initialization is instantaneous
    m_Idle = false;
    r1     = 0x00;
    answer(&r1, 1);
    break;
  case 58: { // READ_OCR: powered up, high capacity
    uint8_t r3[5] = {r1, 0xC0, 0xFF, 0x80, 0x00};
    answer(r3, 5);
    } break;
  case 16: // SET_BLOCKLEN: always 512
  case 59: // CRC_ON_OFF: ignored
    answer(&r1, 1);
    break;
  case 17: // READ_SINGLE_BLOCK
  case 24: // WRITE_SINGLE_BLOCK
    if (arg >= m_Sectors) {
      r1 = 0x40; // parameter error
      answer(&r1, 1);
      break;
    }
    r1         = 0x00;
    tr.block   = true;
    tr.write   = cmd == 24;
    tr.data.assign(512, 0);
    m_DataBytes += 512;
    if (cmd == 17) {
      // Ncr, R1, busy, start block token, sector, CRC
      readSector(arg, tr.data.data());
      uint16_t crc = crc16(tr.data.data(), 512);
      m_Out.assign({0xff, 0x00, 0xff, 0xfe});
      m_Out.insert(m_Out.end(), tr.data.begin(), tr.data.end());
      m_Out.push_back((uint8_t)(crc >> 8));
      m_Out.push_back((uint8_t)crc);
      m_OutPos  = 0;
      m_OutData = 4;
    } else {
      answer(&r1, 1);
      m_RecvSector = arg;
      m_RecvLen    = 0;
      m_Recv       = e_RecvToken;
    }
    break;
  default:
    tr.known = false;
    r1      |= 0x04; // illegal command
    answer(&r1, 1);
    break;
  }
  tr.r1 = r1;
  m_Log.push_back(move(tr));
  m_Active = m_Forgotten + (int64_t)m_Log.size() - 1;
}

// rising clock: samples MOSI
void SdCard::rise(SimPorts& io, bool clock_high)
{
  uint32_t mosi = (uint32_t)io.get(m_Mosi) & 1;
  if (m_Recv == e_RecvToken) {
    // hunts for the start block token (0xfe after 0xff bytes), which also
    // gives the byte alignment
    m_InShift = ((m_InShift << 1) | mosi) & 0xff;
    if (m_InShift == 0xfe) {
      m_InShift = 0;
      m_InBits  = 0;
      m_RecvLen = 0;
      m_Recv    = e_RecvData;
    }
    return;
  }
  if (m_Recv == e_RecvNone && m_CmdLen == 0 && m_InBits == 0) {
    // idle: a command starts with a zero (the start bit), which resynchronizes
    // the bytes (reading an answer clocks any number of bits)
    if (mosi) return;
    m_CmdTime  = io.time(clock_high);
    m_CmdCycle = io.cycle();
  }
  m_InShift = ((m_InShift << 1) | mosi) & 0xff;
  if (++m_InBits < 8) return;
  uint8_t by = (uint8_t)m_InShift;
  m_InShift  = 0;
  m_InBits   = 0;
  t_sdcard_tr *tr = active();
  switch (m_Recv) {
  case e_RecvNone:
    m_Cmd[m_CmdLen++] = by;
    if (m_CmdLen == 6) {
      m_CmdLen = 0;
      exec();
    }
    break;
  case e_RecvData:
    if (tr != NULL && tr->write) {
      tr->data[m_RecvLen] = by;
      ++tr->bytes;
    }
    if (++m_RecvLen == 512) {
      m_RecvLen = 0;
      m_Recv    = e_RecvCrc;
    }
    break;
  case e_RecvCrc:
    if (++m_RecvLen == 2) {
      // the CRC is not checked
      if (tr != NULL && tr->write) {
        memcpy(m_Written[m_RecvSector].data(), tr->data.data(), 512);
        tr->done = true;
      }
      m_Recv = e_RecvNone;
      // data response (accepted), then a busy byte
      const uint8_t ack[2] = {0x05, 0x00};
      answer(ack, 2);
    }
    break;
  default:
    break;
  }
}

// falling clock: outputs the next bit on MISO
void SdCard::fall()
{
  if (m_OutPos >= m_Out.size() * 8) {
    m_MisoV = true; // idle high
    return;
  }
  size_t by = m_OutPos >> 3;
  m_MisoV   = (m_Out[by] >> (7 - (m_OutPos & 7))) & 1;
  if ((m_OutPos & 7) == 7 && m_OutData >= 0 && by >= (size_t)m_OutData && by < (size_t)m_OutData + 512) {
    t_sdcard_tr *tr = active();
    if (tr != NULL && ++tr->bytes == 512) tr->done = true;
  }
  ++m_OutPos;
}

void SdCard::cycle(SimPorts& io, bool clock_high)
{
  bool csn  = io.get(m_Csn) & 1;
  bool clk  = io.get(m_Clk) & 1;
  bool rose = clk && !m_PrevClk;
  bool fell = !clk && m_PrevClk;
  m_PrevClk = clk;
  if (csn) {
    // deselected: the clock is ignored, the command framing restarts, a pending
    // answer is kept (some hosts deselect between a command and its answer)
    if (m_Selected && m_Recv == e_RecvNone) {
      m_InShift = 0;
      m_InBits  = 0;
      m_CmdLen  = 0;
    }
    m_Selected = false;
  } else {
    m_Selected = true;
    if (rose) rise(io, clock_high);
    if (fell) fall();
  }
  io.set(m_Miso, csn ? 1 : (m_MisoV ? 1 : 0));
}

// keeps the commands from the first one at or after t, and the last one
void SdCard::forget(uint64_t t)
{
  if (m_Log.empty()) return;
  auto   I = lower_bound(m_Log.begin(), m_Log.end(), t,
                         [](const t_sdcard_tr& tr, uint64_t t) { return tr.time < t; });
  size_t k = min((size_t)(I - m_Log.begin()), m_Log.size() - 1);
  if (k == 0) return;
  for (size_t i = 0; i < k; ++i) m_DataBytes -= m_Log[i].data.size();
  keepFrom(m_Log, k);
  m_Forgotten += (int64_t)k;
}

void createSdcard(const t_periph_options& opts, vector<unique_ptr<SimDevice> >& _created)
{
  FILE    *f       = NULL;
  uint32_t sectors = 1u << 21; // blank card: 1 GB
  if (!opts.sdcard.empty()) {
    f = fopen(opts.sdcard.c_str(), "rb");
    if (f == NULL) {
      fprintf(stderr, "<error> --sdcard: cannot open '%s'\n", opts.sdcard.c_str());
      exit(1);
    }
    sd_fseek64(f, 0, SEEK_END);
    int64_t size = (int64_t)sd_ftell64(f);
    sectors      = (uint32_t)min<int64_t>((size + 511) / 512, 0xffffffffll);
    fprintf(stderr, "sdcard: %s, %u sectors\n", opts.sdcard.c_str(), sectors);
  }
  _created.push_back(unique_ptr<SimDevice>(new SdCard(f, opts.sdcard, sectors)));
}

// -----------------------------------------------------------------------------

// commands received by the SD card, and the sector of the selected one
class PeriphSdCard : public Peripheral
{
public:
  PeriphSdCard(const SdCard& card) : m_Card(card) {}
  string name() const override { return "sdcard"; }
  void   decode() override { m_Follow = true; }
  void   refresh() override {} // commands are recorded by the device
  string info(PeriphHost& host) override;
  string help() const override;
  void   draw(TermScreen& scr, int y0, int y1, PeriphHost& host) override;
  bool   key(int k, PeriphHost& host) override;

private:
  const SdCard& m_Card;
  int           m_Sel     = 0;
  int           m_Top     = 0;
  int           m_PageH   = 1;
  int           m_DumpTop = 0; // first row of the sector dump
  int           m_DumpH   = 1;
  bool          m_Follow  = true; // selects the command at the cursor
  int64_t       m_Forgotten = 0;  // forgotten commands, at the last sync

  int  atCursor(PeriphHost& host) const;
  void sync();
  static string label(const t_sdcard_tr& tr);
};

Peripheral *SdCard::view()
{
  return new PeriphSdCard(*this);
}

// last command started at or before the cursor, -1 if none
int PeriphSdCard::atCursor(PeriphHost& host) const
{
  const auto& log = m_Card.log();
  auto I = upper_bound(log.begin(), log.end(), host.cursor(),
                       [](uint64_t t, const t_sdcard_tr& tr) { return t < tr.time; });
  return (int)(I - log.begin()) - 1;
}

// keeps the selection on its command when older ones are forgotten
void PeriphSdCard::sync()
{
  int d = (int)(m_Card.forgotten() - m_Forgotten);
  m_Forgotten = m_Card.forgotten();
  m_Sel = max(0, m_Sel - d);
  m_Top = max(0, m_Top - d);
}

string PeriphSdCard::label(const t_sdcard_tr& tr)
{
  if (!tr.known) return "unknown";
  switch (tr.cmd) {
  case 0:  return "go idle";
  case 8:  return "send if cond";
  case 55: return "app cmd";
  case 41: return tr.app ? "send op cond" : "send op cond (no CMD55)";
  case 58: return "read OCR";
  case 16: return "set block length";
  case 59: return "CRC on/off";
  case 17: return "read block";
  case 24: return "write block";
  default: return "";
  }
}

string PeriphSdCard::info(PeriphHost& host)
{
  int c = atCursor(host);
  return "sdcard SPI sd_* │ " + m_Card.image() + ", " + to_string(m_Card.sectors()) + " sectors │ "
       + to_string(m_Card.forgotten() + (int64_t)m_Card.log().size()) + " commands"
       + (c >= 0 ? " │ #" + to_string(m_Card.forgotten() + c) + " at the cursor" : "");
}

string PeriphSdCard::help() const
{
  return "↑↓ command  PgUp/Dn page  Home/End first/last  ⏎ go to  d/D scroll the sector";
}

bool PeriphSdCard::key(int k, PeriphHost& host)
{
  sync();
  int n = (int)m_Card.log().size();
  if (n == 0) return false;
  switch (k) {
  case K_Up:   case 'k': m_Sel = max(0, m_Sel - 1); break;
  case K_Down: case 'j': m_Sel = min(n - 1, m_Sel + 1); break;
  case K_PgUp: m_Sel = max(0, m_Sel - max(1, m_PageH - 1)); break;
  case K_PgDn: m_Sel = min(n - 1, m_Sel + max(1, m_PageH - 1)); break;
  case K_Home: case 'g': m_Sel = 0; break;
  case K_End:  case 'G': m_Sel = n - 1; break;
  case K_Enter: host.moveCursor(m_Card.log()[m_Sel].time); break;
  case 'd': m_DumpTop += max(1, m_DumpH); return true;
  case 'D': m_DumpTop = max(0, m_DumpTop - max(1, m_DumpH)); return true;
  default: return false;
  }
  m_Follow = false;
  return true;
}

void PeriphSdCard::draw(TermScreen& scr, int y0, int y1, PeriphHost& host)
{
  sync();
  const auto& log = m_Card.log();
  int n   = (int)log.size();
  int cur = atCursor(host);
  if (m_Follow && cur >= 0) m_Sel = cur;
  m_Sel   = max(0, min(m_Sel, n - 1));
  char buf[160];
  snprintf(buf, sizeof(buf), " %7s %10s  %-6s %-24s %8s  %-4s %10s  %6s", "#", "cycle", "cmd", "command", "argument", "R1", "sector", "bytes");
  scr.put(0, y0, buf, c_DimFg, -1, A_Bold);
  if (n == 0) {
    scr.put(2, y0 + 2, "no command", c_DimFg, -1);
    return;
  }
  // commands on top, the sector of the selected command below (header and 32 rows,
  // half of the rows or more when the list is short)
  int h     = max(2, y1 - y0 - 1);
  int dumph = min(33, max(h / 2, h - n));
  int listh = max(1, h - dumph);
  m_PageH   = listh;
  if (m_Sel < m_Top) m_Top = m_Sel;
  if (m_Sel >= m_Top + listh) m_Top = m_Sel - listh + 1;
  m_Top = max(0, min(m_Top, max(0, n - listh)));
  for (int r = 0; r < listh && m_Top + r < n; ++r) {
    int i = m_Top + r, y = y0 + 1 + r;
    const t_sdcard_tr& tr = log[i];
    bool    sel = i == m_Sel;
    int16_t bg  = sel ? c_SelBg : -1;
    if (sel) scr.fill(0, scr.w, y, ' ', -1, bg);
    string cmd    = string(tr.app ? "ACMD" : "CMD") + to_string(tr.cmd);
    string sector = tr.block ? to_string(tr.arg) : "";
    string bytes  = tr.block ? to_string(tr.bytes) : "";
    string lbl    = label(tr) + (tr.block && !tr.done ? " (incomplete)" : "");
    snprintf(buf, sizeof(buf), " %7lld %10d  %-6s %-24s %08x  %02x   %10s  %6s", (long long)(m_Card.forgotten() + i), tr.cycle,
             cmd.c_str(), lbl.c_str(), tr.arg, tr.r1, sector.c_str(), bytes.c_str());
    bool ok = tr.known && !(tr.r1 & 0x7e);
    scr.put(0, y, buf, ok ? 252 : c_ErrorFg, bg);
    if (i == cur) scr.put(0, y, "▶", c_CursorFg, bg, A_Bold);
  }
  // sector dump
  int yd = y0 + 1 + listh;
  m_DumpH = max(1, dumph - 1);
  const t_sdcard_tr& tr = log[m_Sel];
  if (dumph < 2) return;
  if (!tr.block) {
    scr.put(0, yd, " no sector transferred", c_DimFg, -1, A_Bold);
    return;
  }
  snprintf(buf, sizeof(buf), " sector %u, %s, %d bytes ", tr.arg, tr.write ? "written" : "read", tr.bytes);
  scr.fill(0, scr.w, yd, ' ', -1, c_StatusBg);
  scr.put(0, yd, buf, c_DimFg, c_StatusBg, A_Bold);
  m_DumpTop = max(0, min(m_DumpTop, 32 - m_DumpH));
  int16_t fg  = tr.write ? c_MemWriteFg : c_MemReadFg;
  const int xh = 8, xa = xh + 16 * 3 + 2;
  for (int r = 0; r < m_DumpH && m_DumpTop + r < 32; ++r) {
    int y  = yd + 1 + r;
    int b0 = (m_DumpTop + r) * 16;
    snprintf(buf, sizeof(buf), "  %03x", b0);
    scr.put(0, y, buf, c_DimFg, -1);
    for (int b = 0; b < 16; ++b) {
      int     i  = b0 + b;
      uint8_t v  = tr.data[i];
      int16_t f  = i < tr.bytes ? fg : 240; // not transferred: dim
      snprintf(buf, sizeof(buf), "%02x", v);
      scr.put(xh + b * 3 + (b >= 8 ? 1 : 0), y, buf, f, -1);
      scr.putChar(xa + b, y, v >= 0x20 && v < 0x7f ? v : '.', f, -1);
    }
  }
}

// LLM assisted <end>
