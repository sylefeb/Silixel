// @sylefeb, OLED screen controllers for silixel_silice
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

// LLM assisted <start>

// controller chips, with the command sets of the Silice OLED drivers
typedef enum {
  e_SSD1351, e_SSD1331,  // SSD13xx: 15 column, 75 row, 5C write RAM, A0 color depth
  e_ST7789,  e_ILI9341   // ST77xx: 2A column, 2B row, 2C write RAM, 3A color depth
} e_oled_chip;

// screen variant: controller and resolution
typedef struct {
  e_oled_chip chip;
  int         w, h;
} t_oled_variant;

// pixel written by the controller, in the frame memory
typedef struct {
  uint64_t time;
  uint32_t rgb;     // 0xRRGGBB
  uint16_t x, y;
} t_oled_write;

// framebuffer value of a pixel never written
const uint32_t c_OledNoPixel = 0xff000000;

// screen content over time
typedef struct {
  t_oled_variant            variant;
  vector<t_oled_write>      writes;
  int64_t                   forgotten  = 0;  // writes forgotten before writes[0]
  int                       snap_every = 1;  // writes between snapshots
  vector<vector<uint32_t> > snaps;           // framebuffer before writes[i * snap_every]
  vector<uint32_t>          fb;              // framebuffer after the last write
  vector<int>               commands;        // indices of the command bytes (in t_spi::bytes)
  vector<int>               ram_writes;      // indices of the write RAM commands
} t_oled;

// known variants, in menu order
const vector<t_oled_variant>& oledVariants();
// e.g. SSD1351 128x128
string oledVariantName(const t_oled_variant& v);
bool   sameVariant(const t_oled_variant& a, const t_oled_variant& b);
// true if the chips share their command set
bool   sameCommandSet(e_oled_chip a, e_oled_chip b);
// parses <chip>[:<w>x<h>] (e.g. st7789:240x240), returns false and sets _err on failure
bool   parseOledVariant(const string& str, t_oled_variant& _v, string& _err);
// name of a command of the chip, empty if unknown
string oledCommandName(e_oled_chip chip, uint8_t cmd);
// smallest known variant with the command set of chip containing w x h pixels,
// returns false if none fits (_v is then custom)
bool   guessOledVariant(e_oled_chip chip, int w, int h, t_oled_variant& _v);

// controller: windowed writes in the frame memory, the window wraps to its start
class OledController
{
public:
  OledController(const t_oled_variant& v = t_oled_variant{e_SSD1351, 128, 128});
  void reset();
  // changes the variant, the state is kept with the same command set
  void setVariant(const t_oled_variant& v);
  // processes a byte, returns true and sets _w (but its time) on a pixel write
  bool byte(uint8_t b, bool dc, bool& _ram_write, t_oled_write& _w);
  // rows and columns exchanged (ST77xx MADCTL MV)
  bool exchanged() const { return m_MV; }
  // size of the frame memory addressed by the writes so far
  int  usedW() const { return m_UsedW; }
  int  usedH() const { return m_UsedH; }

private:
  enum { e_Idle, e_Bounds, e_Mode, e_Madctl, e_Write } m_State = e_Idle;
  t_oled_variant m_V;
  bool           m_SSD;
  bool           m_666   = false;
  bool           m_MY    = false, m_MX = false, m_MV = false;
  int            m_Step  = 0;
  bool           m_X0    = true;  // bounds of x (else y)
  int            m_XStart, m_XEnd, m_YStart, m_YEnd;
  int            m_X, m_Y;
  int            m_UsedW = 0, m_UsedH = 0;
  uint8_t        m_C[3];
};

// starts the screen content of the variant, empty
void   oledStart(t_oled& _oled, const t_oled_variant& v);
// appends a pixel write
void   oledWrite(t_oled& _oled, const t_oled_write& w);
// forgets the writes before t (by blocks between snapshots)
void   oledForget(t_oled& _oled, uint64_t t);
// number of writes (in writes) at or before t
int    oledWritesAt(const t_oled& oled, uint64_t t);
// framebuffer after n writes (in writes)
void   oledFramebuffer(const t_oled& oled, int n, vector<uint32_t>& _fb);

// LLM assisted <end>
