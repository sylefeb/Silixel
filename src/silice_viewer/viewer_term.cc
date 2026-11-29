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

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <algorithm>

#if defined(_WIN32)
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#if !defined(__wasi__)
#include <termios.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#elif __has_include(<poll.h>)
#include <poll.h>
#define HAS_POLL 1
#endif
#endif

#include "viewer_term.h"

// LLM assisted <start>

// -----------------------------------------------------------------------------

static bool        g_Open = false;
static vector<int> g_Pending; // bytes read ahead (while waiting for a size report)

#if defined(_WIN32)
static DWORD g_InMode = 0, g_OutMode = 0;
static UINT  g_OutCP  = 0;
#elif !defined(__wasi__)
static struct termios g_Termios;
static volatile bool  g_Resized = false;
static void onResize(int) { g_Resized = true; }
#endif

static void termWrite(const string& s)
{
  fwrite(s.data(), 1, s.size(), stdout);
  fflush(stdout);
}

void termOpen()
{
  if (g_Open) return;
#if defined(_WIN32)
  HANDLE in  = GetStdHandle(STD_INPUT_HANDLE);
  HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  GetConsoleMode(in, &g_InMode);
  GetConsoleMode(out, &g_OutMode);
  g_OutCP = GetConsoleOutputCP();
  SetConsoleMode(in, (g_InMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT))
                     | ENABLE_VIRTUAL_TERMINAL_INPUT);
  SetConsoleMode(out, g_OutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT);
  SetConsoleOutputCP(CP_UTF8);
  _setmode(_fileno(stdout), _O_BINARY);
#elif !defined(__wasi__)
  tcgetattr(0, &g_Termios);
  struct termios raw = g_Termios;
  raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
  raw.c_oflag &= ~(OPOST);
  raw.c_cflag |= CS8;
  raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
  raw.c_cc[VMIN]  = 1;
  raw.c_cc[VTIME] = 0;
  tcsetattr(0, TCSAFLUSH, &raw);
  // resizing interrupts the key reads
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = onResize;
  sigaction(SIGWINCH, &sa, NULL);
#endif
  g_Open = true;
  // alternate screen, hidden cursor, no auto-wrap
  termWrite("\x1b[?1049h\x1b[?25l\x1b[?7l\x1b[2J");
}

void termClose()
{
  if (!g_Open) return;
  termWrite("\x1b[0m\x1b[2J\x1b[?7h\x1b[?25h\x1b[?1049l");
#if defined(_WIN32)
  SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_InMode);
  SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), g_OutMode);
  SetConsoleOutputCP(g_OutCP);
#elif !defined(__wasi__)
  tcsetattr(0, TCSAFLUSH, &g_Termios);
#endif
  g_Open = false;
}

// -----------------------------------------------------------------------------

static int readByte()
{
  if (!g_Pending.empty()) {
    int c = g_Pending.front();
    g_Pending.erase(g_Pending.begin());
    return c;
  }
  unsigned char c;
#if defined(_WIN32)
  DWORD n = 0;
  if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &n, NULL) || n != 1) return K_EOF;
#else
  while (true) {
    ssize_t r = read(0, &c, 1);
    if (r == 1) break;
#if !defined(__wasi__)
    if (r < 0 && errno == EINTR) {
      if (g_Resized) { g_Resized = false; return K_Resize; }
      continue;
    }
#endif
    return K_EOF;
  }
#endif
  return c;
}

// size reported by the terminal on a cursor position request (ESC[6n)
static bool querySizeByCursor(int& _w, int& _h)
{
#if !defined(_WIN32)
  if (!isatty(0) || !isatty(1)) return false;
#endif
  termWrite("\x1b" "7\x1b[9999;9999H\x1b[6n\x1b" "8");
  // reply is ESC [ rows ; cols R, other bytes are kept for termKey
  vector<int> other;
  while (true) {
    int c = readByte();
    if (c == K_EOF) break;
    if (c != 0x1b) { other.push_back(c); continue; }
    string seq;
    int    n = readByte();
    if (n != '[') { other.push_back(c); if (n != K_EOF) other.push_back(n); continue; }
    while (true) {
      n = readByte();
      if (n == K_EOF || (n >= 0x40 && n <= 0x7e)) break;
      seq += (char)n;
    }
    int r = 0, col = 0;
    if (n == 'R' && sscanf(seq.c_str(), "%d;%d", &r, &col) == 2) {
      g_Pending.insert(g_Pending.end(), other.begin(), other.end());
      _w = col; _h = r;
      return _w > 0 && _h > 0;
    }
    // another sequence (a key), kept
    other.push_back(0x1b); other.push_back('[');
    for (char s : seq) other.push_back((unsigned char)s);
    if (n != K_EOF) other.push_back(n);
  }
  g_Pending.insert(g_Pending.end(), other.begin(), other.end());
  return false;
}

bool termQuerySize(int& _w, int& _h)
{
#if defined(_WIN32)
  CONSOLE_SCREEN_BUFFER_INFO info;
  if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
    _w = info.srWindow.Right  - info.srWindow.Left + 1;
    _h = info.srWindow.Bottom - info.srWindow.Top  + 1;
    return true;
  }
#elif !defined(__wasi__)
  struct winsize ws;
  if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
    _w = ws.ws_col; _h = ws.ws_row;
    return true;
  }
#endif
  return querySizeByCursor(_w, _h);
}

// -----------------------------------------------------------------------------

bool termStyledOutput()
{
#if defined(_WIN32)
  HANDLE out  = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD  mode = 0;
  return GetConsoleMode(out, &mode)
      && SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT);
#else
  return isatty(1);
#endif
}

bool termInputPending()
{
#if defined(_WIN32)
  HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
  if (GetFileType(in) == FILE_TYPE_PIPE) {
    DWORD avail = 0;
    return PeekNamedPipe(in, NULL, 0, NULL, &avail, NULL) && avail > 0;
  }
  // events other than key presses are discarded
  while (true) {
    INPUT_RECORD rec;
    DWORD        n = 0;
    if (!PeekConsoleInputW(in, &rec, 1, &n) || n == 0) return false;
    if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown
     && rec.Event.KeyEvent.uChar.UnicodeChar != 0) return true;
    ReadConsoleInputW(in, &rec, 1, &n);
  }
#elif !defined(__wasi__)
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(0, &fds);
  struct timeval tv = {0, 0};
  return select(1, &fds, NULL, NULL, &tv) > 0;
#elif defined(HAS_POLL)
  struct pollfd p;
  p.fd      = 0;
  p.events  = POLLIN;
  p.revents = 0;
  return poll(&p, 1, 0) > 0 && (p.revents & POLLIN);
#else
  return false;
#endif
}

bool termKeyPending()
{
  if (!g_Pending.empty()) return true;
#if !defined(_WIN32) && !defined(__wasi__)
  if (g_Resized) return true;
#endif
  return termInputPending();
}

int termKey()
{
#if !defined(_WIN32) && !defined(__wasi__)
  if (g_Resized && g_Pending.empty()) { g_Resized = false; return K_Resize; }
#endif
  int c = readByte();
  if (c == K_EOF || c == K_Resize) return c;
  if (c == '\r' || c == '\n') return K_Enter;
  if (c == 127 || c == 8)     return K_Backspace;
  if (c != 0x1b) {
    // UTF-8 sequences are skipped
    if (c >= 0xc0) {
      int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
      for (int i = 0; i < n; ++i) readByte();
      return K_Unknown;
    }
    return c;
  }
  // escape sequence (a bare ESC waits for the next byte, there is no timed read under WASI)
  int n = readByte();
  if (n != '[' && n != 'O') return K_Unknown;
  string params;
  int    f;
  while (true) {
    f = readByte();
    if (f == K_EOF) return K_EOF;
    if (f >= 0x40 && f <= 0x7e) break;
    params += (char)f;
  }
  int a = 0, mod = 1;
  sscanf(params.c_str(), "%d;%d", &a, &mod);
  bool shift = mod == 2 || mod == 4 || mod == 6 || mod == 8;
  bool ctrl  = mod >= 5;
  switch (f) {
  case 'A': return shift ? K_ShiftUp   : K_Up;
  case 'B': return shift ? K_ShiftDown : K_Down;
  case 'C': return ctrl ? K_CtrlRight : shift ? K_ShiftRight : K_Right;
  case 'D': return ctrl ? K_CtrlLeft  : shift ? K_ShiftLeft  : K_Left;
  case 'H': return K_Home;
  case 'F': return K_End;
  case '~':
    switch (a) {
    case 1: case 7: return K_Home;
    case 4: case 8: return K_End;
    case 3: return K_Delete;
    case 5: return K_PgUp;
    case 6: return K_PgDn;
    }
    return K_Unknown;
  }
  return K_Unknown;
}

// -----------------------------------------------------------------------------

int utf8Length(const string& s)
{
  int n = 0;
  for (unsigned char c : s) n += (c & 0xc0) != 0x80;
  return n;
}

void utf8Append(string& s, uint32_t ch)
{
  if (ch < 0x80) {
    s += (char)ch;
  } else if (ch < 0x800) {
    s += (char)(0xc0 | (ch >> 6));
    s += (char)(0x80 | (ch & 0x3f));
  } else if (ch < 0x10000) {
    s += (char)(0xe0 | (ch >> 12));
    s += (char)(0x80 | ((ch >> 6) & 0x3f));
    s += (char)(0x80 | (ch & 0x3f));
  } else {
    s += (char)(0xf0 | (ch >> 18));
    s += (char)(0x80 | ((ch >> 12) & 0x3f));
    s += (char)(0x80 | ((ch >> 6) & 0x3f));
    s += (char)(0x80 | (ch & 0x3f));
  }
}

void TermScreen::resize(int w_, int h_)
{
  w = max(1, w_); h = max(1, h_);
  m_Back.assign(w * h, t_cell{' ', -1, -1, 0});
  m_Front = m_Back;
  m_FullRedraw = true;
}

void TermScreen::clear()
{
  for (auto& c : m_Back) c = t_cell{' ', -1, -1, 0};
  images.clear();
}

void TermScreen::putChar(int x, int y, uint32_t ch, int32_t fg, int32_t bg, uint8_t attr)
{
  if (x < 0 || y < 0 || x >= w || y >= h) return;
  m_Back[x + y * w] = t_cell{ch, fg, bg, attr};
}

int TermScreen::put(int x, int y, const string& utf8, int32_t fg, int32_t bg, uint8_t attr, int max_x)
{
  if (max_x < 0 || max_x > w) max_x = w;
  size_t i = 0;
  while (i < utf8.size() && x < max_x) {
    unsigned char c = utf8[i];
    uint32_t ch;
    int      n;
    if      (c < 0x80) { ch = c;        n = 0; }
    else if (c < 0xe0) { ch = c & 0x1f; n = 1; }
    else if (c < 0xf0) { ch = c & 0x0f; n = 2; }
    else               { ch = c & 0x07; n = 3; }
    ++i;
    for (int k = 0; k < n && i < utf8.size(); ++k, ++i) {
      ch = (ch << 6) | (utf8[i] & 0x3f);
    }
    if (ch == '\t') ch = ' ';
    putChar(x++, y, ch, fg, bg, attr);
  }
  return x;
}

void TermScreen::fill(int x0, int x1, int y, uint32_t ch, int32_t fg, int32_t bg, uint8_t attr)
{
  for (int x = max(0, x0); x < min(w, x1); ++x) putChar(x, y, ch, fg, bg, attr);
}

void TermScreen::setBg(int x, int y, int32_t bg)
{
  if (x < 0 || y < 0 || x >= w || y >= h) return;
  m_Back[x + y * w].bg = bg;
}

static void sgrColor(string& out, int code, int32_t color)
{
  char buf[32];
  if (color < 0) return;
  if (color & 0x1000000) {
    snprintf(buf, sizeof(buf), ";%d;2;%d;%d;%d", code, (color >> 16) & 255, (color >> 8) & 255, color & 255);
  } else {
    snprintf(buf, sizeof(buf), ";%d;5;%d", code, color);
  }
  out += buf;
}

static void sgr(string& out, const t_cell& c)
{
  out += "\x1b[0";
  if (c.attr & A_Bold)      out += ";1";
  if (c.attr & A_Dim)       out += ";2";
  if (c.attr & A_Underline) out += ";4";
  if (c.attr & A_Reverse)   out += ";7";
  sgrColor(out, 38, c.fg);
  sgrColor(out, 48, c.bg);
  out += "m";
}

void TermScreen::diff(const function<void(int x, int y, const t_cell& c)>& changed)
{
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const t_cell& b = m_Back[x + y * w];
      t_cell&       f = m_Front[x + y * w];
      if (!m_FullRedraw && b.ch == f.ch && b.fg == f.fg && b.bg == f.bg && b.attr == f.attr) continue;
      changed(x, y, b);
      f = b;
    }
  }
  m_FullRedraw = false;
}

uint32_t termColorRGB(int32_t c, uint32_t dflt)
{
  if (c < 0)           return dflt;
  if (c & 0x1000000)   return (uint32_t)c & 0xffffff;
  c &= 255;
  if (c < 16) {
    static const uint32_t base[16] = {
      0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xc0c0c0,
      0x808080, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff };
    return base[c];
  }
  if (c >= 232) {
    uint32_t g = 8 + (c - 232) * 10;
    return (g << 16) | (g << 8) | g;
  }
  // 6x6x6 cube
  c -= 16;
  auto lvl = [](int v) -> uint32_t { return v == 0 ? 0 : 55 + v * 40; };
  return (lvl(c / 36) << 16) | (lvl((c / 6) % 6) << 8) | lvl(c % 6);
}

// -----------------------------------------------------------------------------

class TermDisplay : public Display
{
public:
  void open() override  { termOpen(); }
  void close() override { termClose(); }
  bool querySize(TermScreen& scr, int& _w, int& _h) override
  {
    scr.cell_w = scr.cell_h = 0;
    return termQuerySize(_w, _h);
  }
  int  key() override        { return termKey(); }
  bool keyPending() override { return termKeyPending(); }
  void flush(TermScreen& scr) override
  {
    string out;
    if (scr.fullRedraw()) out += "\x1b[0m\x1b[2J";
    bool   have_style = false;
    t_cell style      = {0, -1, -1, 0};
    int    cx = -1, cy = -1;
    scr.diff([&](int x, int y, const t_cell& b) {
      if (cx != x || cy != y) {
        char buf[32];
        snprintf(buf, sizeof(buf), "\x1b[%d;%dH", y + 1, x + 1);
        out += buf;
      }
      if (!have_style || style.fg != b.fg || style.bg != b.bg || style.attr != b.attr) {
        sgr(out, b);
        style = b; have_style = true;
      }
      utf8Append(out, b.ch);
      cx = x + 1; cy = y;
    });
    if (!out.empty()) {
      out += "\x1b[0m";
      termWrite(out);
    }
  }
};

Display& terminalDisplay()
{
  static TermDisplay d;
  return d;
}

// LLM assisted <end>
