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

#pragma once

#include <vector>
#include <string>
#include <cstdint>
using namespace std;

#include "viewer_periph.h"

// LLM assisted <start>

// data phase of a command
typedef enum {
  e_DataNone,   // none, or ignored
  e_DataRead,   // memory read at the address
  e_DataWrite,  // memory write at the address
  e_DataReg     // register read (SpiMem::regByte)
} e_spimem_data;

// command of a SPI memory: phases after the command byte
// (in QPI mode every phase uses 4 lines)
typedef struct {
  const char   *label        = "";
  int           addr_bits    = 0;  // 0 or 24
  int           addr_lines   = 1;  // 1, 2 or 4
  int           mode_clocks  = 0;  // clocks of mode bits (on the address lines)
  int           dummy_clocks = 0;
  int           data_lines   = 1;
  e_spimem_data data         = e_DataNone;
  int           qpi          = -1;    // enters (1) or exits (0) QPI mode, -1 if neither
  bool          continuous   = false; // mode bits M5-4 = 10: the next transaction has no command
  bool          reset        = false;
} t_spimem_cmd;

// transaction (chip select low)
typedef struct {
  uint64_t     time;      // trace time of the selection
  int          cycle;
  uint8_t      cmd;
  bool         known;     // command decoded
  bool         cont;      // continuous read: no command byte
  bool         qpi;       // command in QPI mode
  t_spimem_cmd spec;
  uint32_t     addr;
  int          bytes;     // data bytes transferred
  bool         conflict;  // the memory and the design drove a line together
} t_spimem_tr;

// SPI memory: clock, chip select, and either SPI (mosi, miso) or split QSPI
// (io_o, io_oe, io_i) pins; data is sampled on the rising edges of the SPI clock
// and output on the falling edges (SPI mode 0)
// QSPI lines: the memory reads the lines the design drives (io_oe, io_o), the
// design reads the lines (io_i): its own outputs, or those of the memory
class SpiMem : public SimDevice
{
public:
  SpiMem(const string& name, const string& prefix, size_t size);
  string name() const override { return m_Name; }
  bool   bind(SimPorts& io) override;
  void   cycle(SimPorts& io, bool clock_high) override;
  Peripheral *view() override;
  uint64_t historyBytes() const override { return m_Log.capacity() * sizeof(t_spimem_tr); }
  void     forget(uint64_t t) override;
  // initial content: file[@offset] (offset in decimal or 0x hexadecimal)
  bool   load(const string& spec, string& _err);
  const vector<t_spimem_tr>& log()    const { return m_Log; }
  // transactions forgotten before log()[0]
  int64_t                    forgotten() const { return m_Forgotten; }
  const vector<uint8_t>&     memory() const { return m_Mem; }
  string pins() const { return m_Pins; }

protected:
  // spec of a command, false if unknown (the transaction is ignored)
  virtual bool    command(uint8_t cmd, t_spimem_cmd& _spec) = 0;
  // byte i of a register read
  virtual uint8_t regByte(uint8_t cmd, int i) = 0;
  bool            m_Qpi = false;

private:
  typedef enum { e_Cmd, e_Addr, e_Mode, e_Dummy, e_Data, e_Ignore } e_phase;

  string          m_Name, m_Prefix, m_Pins;
  vector<uint8_t> m_Mem;
  // ports
  int      m_ClkP = -1, m_Csn = -1;
  int      m_Mosi = -1, m_Miso = -1; // SPI
  int      m_IoO  = -1, m_IoI  = -1, m_IoOe = -1; // QSPI (io_oe is optional: all driven if absent)
  uint32_t m_Drive    = 0;     // QSPI lines driven by the memory (mask), and their values
  uint32_t m_DriveV   = 0;
  // transaction
  bool     m_Clk      = false; // previous SPI clock
  bool     m_Selected = false;
  uint64_t m_BeginTime  = 0;
  int      m_BeginCycle = 0;
  e_phase  m_Phase    = e_Cmd;
  uint32_t m_Shift    = 0;
  int      m_Count    = 0;     // bits (command, address, data in) or clocks (mode, dummy) of the phase
  t_spimem_cmd m_Spec;
  uint8_t  m_Cmd      = 0;
  uint32_t m_Addr     = 0;
  uint8_t  m_Out      = 0;     // byte being output
  int      m_OutBits  = 0;     // bits left in m_Out
  int      m_RegIndex = 0;
  bool     m_Continuous = false; // continuous read: the next transaction starts at the address
  bool     m_ContNext   = false;
  int      m_QpiNext    = -1;
  uint8_t  m_ContCmd    = 0;
  t_spimem_cmd m_ContSpec;
  vector<t_spimem_tr> m_Log;
  int64_t  m_Forgotten  = 0;

  bool     quad() const { return m_IoO >= 0; }
  int      lines() const;
  uint32_t input(SimPorts& io, int lines);
  uint32_t designOe(SimPorts& io) const;
  void     output(SimPorts& io, uint32_t v, int lines);
  void     resolve(SimPorts& io);
  void     begin(SimPorts& io, bool clock_high);
  void     logTransaction(bool known, bool cont);
  void     end(SimPorts& io);
  void     decodeCommand(uint8_t cmd);
  void     nextPhase();
  void     rise(SimPorts& io);
  void     fall(SimPorts& io);
};

// LLM assisted <end>
