// @sylefeb, terminal for silixel_silice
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
#include <functional>
#include <cstdint>
using namespace std;

// LLM assisted <start>

// keys returned by termKey (other keys are returned as their ASCII code)
enum {
  K_EOF = -1,
  K_Up  = 0x10000, K_Down, K_Left, K_Right,
  K_ShiftUp, K_ShiftDown, K_ShiftLeft, K_ShiftRight,
  K_CtrlLeft, K_CtrlRight,
  K_PgUp, K_PgDn, K_Home, K_End, K_Delete,
  K_Enter, K_Backspace, K_Resize, K_Unknown
};

// raw mode, alternate screen, hidden cursor (under WASI the host sets raw mode)
void termOpen();
// restores the terminal, can be called several times
void termClose();
// queries the terminal size, returns false if unknown
bool termQuerySize(int& _w, int& _h);
// waits for a key
int  termKey();
// true if a key is waiting (does not wait; false where this cannot be known)
bool termKeyPending();
// true if stdout is a terminal that takes escape sequences (enables them on Windows)
bool termStyledOutput();
// true if bytes wait on the standard input (does not wait; false where this cannot be known)
bool termInputPending();

// cell attributes
enum { A_Bold = 1, A_Dim = 2, A_Underline = 4, A_Reverse = 8 };

typedef struct {
  uint32_t ch;
  int32_t  fg, bg;   // 256 colors palette or termRGB, -1 is the terminal default
  uint8_t  attr;
} t_cell;

// 24 bits color (0xRRGGBB) for t_cell
inline int32_t termRGB(uint32_t rgb) { return (int32_t)(0x1000000 | (rgb & 0xffffff)); }
// 0xRRGGBB of a t_cell color (256 colors palette or termRGB), dflt for the terminal default
uint32_t termColorRGB(int32_t c, uint32_t dflt);
// cell background showing the image layer under the cell (terminal default in a terminal)
const int32_t c_Transparent = -2;

// image of the screen, under the cells (web display)
typedef struct {
  int cx = 0, cy = 0, cw = 0, ch = 0; // area, in cells
  int ox = 0, oy = 0;                 // image position in the area, in device pixels
  int dw = 0, dh = 0;                 // shown size, in device pixels (the image is clipped)
  int w = 0, h = 0;                   // image size, in image pixels
  int scale = 1;                      // device pixels per image pixel
  int bx = -1, by = -1;               // beam, in image pixels (-1: none)
  vector<uint32_t> rgb;               // 0xRRGGBB, w x h
} t_screen_image;

// screen back buffer, flushed as the difference with what is displayed
class TermScreen
{
public:
  int w = 0, h = 0;
  void resize(int w, int h);
  void clear();
  void putChar(int x, int y, uint32_t ch, int32_t fg, int32_t bg, uint8_t attr = 0);
  // writes an UTF-8 string, clipped at max_x (excluded, -1 for the screen width), returns the next x
  int  put(int x, int y, const string& utf8, int32_t fg, int32_t bg, uint8_t attr = 0, int max_x = -1);
  // fills a span of cells
  void fill(int x0, int x1, int y, uint32_t ch, int32_t fg, int32_t bg, uint8_t attr = 0);
  // changes the background of a cell
  void setBg(int x, int y, int32_t bg);
  t_cell& at(int x, int y) { return m_Back[x + y * w]; }
  // calls changed for the cells that differ from the last diff (all after resize or
  // invalidate), in screen order, then takes them as displayed
  void diff(const function<void(int x, int y, const t_cell& c)>& changed);
  bool fullRedraw() const { return m_FullRedraw; }
  void invalidate() { m_FullRedraw = true; }
  // pixel size of a cell, 0 for a terminal (images are drawn with cells)
  int  cell_w = 0, cell_h = 0;
  // images under the cells, emptied by clear (used when cell_w > 0)
  vector<t_screen_image> images;
private:
  vector<t_cell> m_Back, m_Front;
  bool           m_FullRedraw = true;
};

// number of codepoints of an UTF-8 string
int utf8Length(const string& s);
// appends a codepoint as UTF-8
void utf8Append(string& s, uint32_t ch);

// display of the viewer: the terminal, or a web page
class Display
{
public:
  virtual ~Display() {}
  virtual void open() = 0;
  // can be called several times
  virtual void close() = 0;
  // size in cells (and sets the cell size of the screen), false if unknown
  virtual bool querySize(TermScreen& scr, int& _w, int& _h) = 0;
  // waits for a key (K_Resize when the display is resized)
  virtual int  key() = 0;
  // true if a key is waiting (does not wait)
  virtual bool keyPending() = 0;
  // displays the changes of the screen
  virtual void flush(TermScreen& scr) = 0;
};

// display on the terminal (term* functions)
Display& terminalDisplay();

// LLM assisted <end>
