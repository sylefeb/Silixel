// @sylefeb, web display of silixel_silice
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
#include <cstring>
#include <cstdlib>
#include <deque>
#include <random>
#include <algorithm>

// LLM assisted <start>

// system headers first: the Windows ones define byte, ambiguous with std::byte
// after a 'using namespace std' (as in the headers of the viewer)
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#endif

#include "viewer_web.h"
#include "viewer_style.h"

#if !defined(__wasi__) && !defined(EMSCRIPTEN)
#define HAS_SOCKETS 1
#if defined(_WIN32)
typedef SOCKET t_sock;
static const t_sock c_NoSock = INVALID_SOCKET;
static void sockClose(t_sock s) { closesocket(s); }
#else
#include <signal.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
typedef int t_sock;
static const t_sock c_NoSock = -1;
static void sockClose(t_sock s) { close(s); }
#endif
#endif

static const char *c_Page =
#include "viewer_web_page.inc"
;

#if defined(HAS_SOCKETS)
bool webAvailable() { return true; }
#else
bool webAvailable() { return false; }
#endif

// -----------------------------------------------------------------------------

// little endian message writer
class Writer
{
public:
  string b;
  void u8(uint32_t v)  { b += (char)(v & 255); }
  void u16(uint32_t v) { u8(v); u8(v >> 8); }
  void u32(uint32_t v) { u16(v); u16(v >> 16); }
  void i32(int32_t v)  { u32((uint32_t)v); }
};

// cell color: 0xRRGGBB, or -1 (default), -2 (transparent)
static int32_t webColor(int32_t c)
{
  return c < 0 ? c : (int32_t)termColorRGB(c, 0);
}

// server -> page messages (M_Page: to the launcher, see webPipeDisplay)
enum { M_Cells = 1, M_Images = 2, M_Bye = 3, M_Page = 4 };

// the view in a page: messages, independent of how they are carried
class WebView : public Display
{
public:
  void open() override {}
  bool querySize(TermScreen& scr, int& _w, int& _h) override
  {
    scr.cell_w = m_CellW; scr.cell_h = m_CellH;
    _w = m_Cols; _h = m_Rows;
    return true;
  }
  int  key() override
  {
    while (m_Keys.empty() && wait(-1)) {}
    if (m_Keys.empty()) return K_EOF;
    int k = m_Keys.front();
    m_Keys.pop_front();
    return k;
  }
  bool keyPending() override
  {
    wait(0);
    return !m_Keys.empty();
  }
  void flush(TermScreen& scr) override;

protected:
  bool m_NewClient = false;  // set by the transport when a page connects: full redraw

  // true if a page is connected
  virtual bool connected() const = 0;
  // receives the page messages (timeout_ms < 0: until something happens), false once closed
  virtual bool wait(int timeout_ms) = 0;
  // sends a message to the page
  virtual void sendMsg(const string& msg) = 0;

  void   message(const string& msg);
  void   sendBye();
  string page() const;

private:
  deque<int> m_Keys;
  int        m_Cols = 120, m_Rows = 40, m_CellW = 0, m_CellH = 0;
  uint64_t   m_ImagesHash = 0;
};

// -----------------------------------------------------------------------------

// M_Cells: u16 cols, rows, u8 full redraw, then runs (u16 y, x, n, n cells:
// u32 codepoint, i32 fg, bg, u8 attr), up to the end of the message
// M_Images: u16 count, then per image: i32 cx, cy, cw, ch, ox, oy, dw, dh, w, h, scale, bx, by,
// u32 beam color, w x h RGB bytes
void WebView::flush(TermScreen& scr)
{
  if (!connected()) return;
  if (m_NewClient) {
    m_NewClient = false;
    scr.invalidate();
    m_ImagesHash = 0;
  }
  Writer w;
  w.u8(M_Cells);
  w.u16(scr.w); w.u16(scr.h);
  w.u8(scr.fullRedraw() ? 1 : 0);
  size_t run_n = 0;    // position of the cell count of the current run
  int    run_x = -1, run_y = -1, count = 0;
  scr.diff([&](int x, int y, const t_cell& c) {
    if (y != run_y || x != run_x) {
      if (count > 0) { w.b[run_n] = (char)(count & 255); w.b[run_n + 1] = (char)(count >> 8); }
      w.u16(y); w.u16(x);
      run_n = w.b.size();
      w.u16(0);
      count = 0;
      run_y = y;
    }
    w.u32(c.ch); w.i32(webColor(c.fg)); w.i32(webColor(c.bg)); w.u8(c.attr);
    ++count;
    run_x = x + 1;
  });
  if (count > 0) { w.b[run_n] = (char)(count & 255); w.b[run_n + 1] = (char)(count >> 8); }
  if (w.b.size() > 6) sendMsg(w.b);
  // images, when they changed
  Writer im;
  im.u8(M_Images);
  im.u16((uint32_t)scr.images.size());
  for (const auto& i : scr.images) {
    for (int v : {i.cx, i.cy, i.cw, i.ch, i.ox, i.oy, i.dw, i.dh, i.w, i.h, i.scale, i.bx, i.by}) im.i32(v);
    im.u32(termColorRGB(c_CursorFg, 0));
    for (uint32_t p : i.rgb) { im.u8(p >> 16); im.u8(p >> 8); im.u8(p); }
  }
  uint64_t hash = 1469598103934665603ull;
  for (unsigned char ch : im.b) hash = (hash ^ ch) * 1099511628211ull;
  if (hash != m_ImagesHash) {
    m_ImagesHash = hash;
    sendMsg(im.b);
  }
}

// the page, with the key codes
string WebView::page() const
{
  static const struct { const char *name; int k; } keys[] = {
    {"Up", K_Up}, {"Down", K_Down}, {"Left", K_Left}, {"Right", K_Right},
    {"ShiftUp", K_ShiftUp}, {"ShiftDown", K_ShiftDown}, {"ShiftLeft", K_ShiftLeft},
    {"ShiftRight", K_ShiftRight}, {"CtrlLeft", K_CtrlLeft}, {"CtrlRight", K_CtrlRight},
    {"PgUp", K_PgUp}, {"PgDn", K_PgDn}, {"Home", K_Home}, {"End", K_End},
    {"Delete", K_Delete}, {"Enter", K_Enter}, {"Backspace", K_Backspace} };
  string k = "{";
  for (const auto& e : keys) k += string(k.size() > 1 ? "," : "") + e.name + ":" + to_string(e.k);
  k += "}";
  string p = c_Page;
  size_t at = p.find("@KEYS@");
  if (at != string::npos) p.replace(at, 6, k);
  return p;
}

// page -> server messages: "k <key>", "s <cols> <rows> <cell width> <cell height>"
void WebView::message(const string& msg)
{
  int a = 0, b = 0, cw = 0, ch = 0;
  if (sscanf(msg.c_str(), "k %d", &a) == 1) {
    m_Keys.push_back(a);
  } else if (sscanf(msg.c_str(), "s %d %d %d %d", &a, &b, &cw, &ch) == 4 && a > 0 && b > 0) {
    m_Cols  = min(a, 1000); m_Rows  = min(b, 1000);
    m_CellW = max(0, min(cw, 256)); m_CellH = max(0, min(ch, 256));
    m_Keys.push_back(K_Resize);
  }
}

void WebView::sendBye()
{
  if (!connected()) return;
  Writer w;
  w.u8(M_Bye);
  sendMsg(w.b);
}

// -----------------------------------------------------------------------------

#if defined(HAS_SOCKETS)

// SHA-1 of the WebSocket handshake
static void sha1(const string& msg, uint8_t _digest[20])
{
  uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
  string   m = msg;
  uint64_t bits = (uint64_t)msg.size() * 8;
  m += (char)0x80;
  while (m.size() % 64 != 56) m += (char)0;
  for (int i = 7; i >= 0; --i) m += (char)((bits >> (i * 8)) & 255);
  auto rol = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
  for (size_t c = 0; c < m.size(); c += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      w[i] = ((uint32_t)(uint8_t)m[c + 4 * i] << 24) | ((uint32_t)(uint8_t)m[c + 4 * i + 1] << 16)
           | ((uint32_t)(uint8_t)m[c + 4 * i + 2] << 8) | (uint32_t)(uint8_t)m[c + 4 * i + 3];
    }
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], cc = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if      (i < 20) { f = (b & cc) | (~b & d);           k = 0x5A827999; }
      else if (i < 40) { f = b ^ cc ^ d;                    k = 0x6ED9EBA1; }
      else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); k = 0x8F1BBCDC; }
      else             { f = b ^ cc ^ d;                    k = 0xCA62C1D6; }
      uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = cc; cc = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += cc; h[3] += d; h[4] += e;
  }
  for (int i = 0; i < 20; ++i) _digest[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

static string base64(const uint8_t *d, int n)
{
  static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  string s;
  for (int i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < n ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
    s += t[(v >> 18) & 63];
    s += t[(v >> 12) & 63];
    s += i + 1 < n ? t[(v >> 6) & 63] : '=';
    s += i + 2 < n ? t[v & 63] : '=';
  }
  return s;
}

// served on 127.0.0.1: HTTP for the page, then a WebSocket
class WebDisplay : public WebView
{
public:
  bool listenOn(int port, bool fixed_port, string& _url, string& _err);
  void close() override;

protected:
  bool connected() const override { return m_Client >= 0; }
  bool wait(int timeout_ms) override
  {
    poll(timeout_ms);
    return m_Listen != c_NoSock;
  }
  void sendMsg(const string& msg) override { sendFrame(2, msg); }

private:
  // connection: an HTTP request, then the page WebSocket once upgraded
  typedef struct { t_sock s; string in; bool ws; string msg; bool dead; } t_conn;

  t_sock         m_Listen = c_NoSock;
  int            m_Port   = 0;
  string         m_Token;
  vector<t_conn> m_Conns;
  int            m_Client = -1;     // index of the page WebSocket in m_Conns, -1 if none

  void poll(int timeout_ms);
  void drop(int c);
  void sweep();
  bool request(t_conn& c);
  bool frames(t_conn& c);
  bool sendAll(t_sock s, const string& d);
  void sendFrame(int opcode, const string& payload);
};

// -----------------------------------------------------------------------------

bool WebDisplay::listenOn(int port, bool fixed_port, string& _url, string& _err)
{
#if defined(_WIN32)
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { _err = "cannot start Winsock"; return false; }
#else
  signal(SIGPIPE, SIG_IGN);
#endif
  for (int p = port; p < port + (fixed_port ? 1 : 100); ++p) {
    t_sock s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == c_NoSock) { _err = "cannot create a socket"; return false; }
#if !defined(_WIN32)
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#endif
    sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family      = AF_INET;
    a.sin_port        = htons((uint16_t)p);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(s, (sockaddr*)&a, sizeof(a)) == 0 && listen(s, 8) == 0) {
      m_Listen = s;
      m_Port   = p;
      break;
    }
    sockClose(s);
  }
  if (m_Listen == c_NoSock) {
    char buf[64];
    snprintf(buf, sizeof(buf), fixed_port ? "port %d is not available" : "no port available from %d", port);
    _err = buf;
    return false;
  }
  random_device rd;
  char buf[32];
  snprintf(buf, sizeof(buf), "%08x%08x", (uint32_t)rd(), (uint32_t)rd());
  m_Token = buf;
  _url = "http://127.0.0.1:" + to_string(m_Port) + "/?t=" + m_Token;
  return true;
}

void WebDisplay::close()
{
  if (m_Listen == c_NoSock) return;
  sendBye();
  for (auto& c : m_Conns) sockClose(c.s);
  m_Conns.clear();
  m_Client = -1;
  sockClose(m_Listen);
  m_Listen = c_NoSock;
#if defined(_WIN32)
  WSACleanup();
#endif
}

void WebDisplay::drop(int c)
{
  m_Conns[c].dead = true;
}

// waits for the sockets (timeout_ms < 0: until something happens), handles the requests
void WebDisplay::poll(int timeout_ms)
{
  if (m_Listen == c_NoSock) return;
  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(m_Listen, &fds);
  t_sock top = m_Listen;
  for (auto& c : m_Conns) { FD_SET(c.s, &fds); top = max(top, c.s); }
  timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  if (select((int)top + 1, &fds, NULL, NULL, timeout_ms < 0 ? NULL : &tv) <= 0) return;
  for (int i = 0; i < (int)m_Conns.size(); ++i) {
    t_conn& c = m_Conns[i];
    if (c.dead || !FD_ISSET(c.s, &fds)) continue;
    char buf[4096];
    int  n = (int)recv(c.s, buf, sizeof(buf), 0);
    if (n <= 0) { drop(i); continue; }
    c.in.append(buf, n);
    bool was_ws = c.ws;
    if (!(c.ws ? frames(c) : request(c))) { drop(i); continue; }
    // a new page replaces the previous one
    if (c.ws && !was_ws) {
      if (m_Client >= 0) drop(m_Client);
      m_Client    = i;
      m_NewClient = true;
    }
  }
  sweep();
  if (FD_ISSET(m_Listen, &fds)) {
    t_sock s = accept(m_Listen, NULL, NULL);
    if (s != c_NoSock) {
      int one = 1;
      setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof(one));
      m_Conns.push_back(t_conn{s, string(), false, string(), false});
    }
  }
}

// closes the dropped connections
void WebDisplay::sweep()
{
  t_sock client = m_Client >= 0 && !m_Conns[m_Client].dead ? m_Conns[m_Client].s : c_NoSock;
  m_Client = -1;
  for (int i = (int)m_Conns.size() - 1; i >= 0; --i) {
    if (m_Conns[i].dead) {
      sockClose(m_Conns[i].s);
      m_Conns.erase(m_Conns.begin() + i);
    }
  }
  for (int i = 0; i < (int)m_Conns.size(); ++i) {
    if (m_Conns[i].s == client) m_Client = i;
  }
}

// value of a header of an HTTP request, empty if absent
static string header(const string& req, const string& name)
{
  size_t p = 0;
  while ((p = req.find("\r\n", p)) != string::npos) {
    p += 2;
    size_t e = req.find("\r\n", p);
    if (e == string::npos || e == p) break;
    size_t c = req.find(':', p);
    if (c != string::npos && c < e && c - p == name.size()
     && equal(name.begin(), name.end(), req.begin() + p,
              [](char a, char b) { return tolower(a) == tolower(b); })) {
      size_t v = c + 1;
      while (v < e && req[v] == ' ') ++v;
      return req.substr(v, e - v);
    }
  }
  return "";
}

// handles an HTTP request, false to close the connection
bool WebDisplay::request(t_conn& c)
{
  size_t end = c.in.find("\r\n\r\n");
  if (end == string::npos) return c.in.size() < 65536;
  string req = c.in.substr(0, end + 2);
  c.in.erase(0, end + 4);
  char method[16] = {0}, target[1024] = {0};
  if (sscanf(req.c_str(), "%15s %1023s", method, target) != 2) return false;
  string path = target, query;
  size_t q = path.find('?');
  if (q != string::npos) { query = path.substr(q + 1); path = path.substr(0, q); }
  bool   token  = query == "t=" + m_Token;
  string origin = header(req, "Origin");
  bool   local  = origin.empty() || origin == "http://127.0.0.1:" + to_string(m_Port)
                                  || origin == "http://localhost:" + to_string(m_Port);
  auto reply = [&](const string& status, const string& type, const string& body) {
    sendAll(c.s, "HTTP/1.1 " + status + "\r\nContent-Type: " + type
                 + "\r\nContent-Length: " + to_string(body.size())
                 + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + body);
    return false;
  };
  if (strcmp(method, "GET") != 0) return reply("405 Method Not Allowed", "text/plain", "");
  if (path == "/" && token) return reply("200 OK", "text/html; charset=utf-8", page());
  if (path == "/ws" && token && local && !header(req, "Sec-WebSocket-Key").empty()) {
    uint8_t d[20];
    sha1(header(req, "Sec-WebSocket-Key") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", d);
    c.ws = sendAll(c.s, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                        "Connection: Upgrade\r\nSec-WebSocket-Accept: " + base64(d, 20) + "\r\n\r\n");
    return c.ws && frames(c);
  }
  if (path == "/" || path == "/ws") return reply("403 Forbidden", "text/plain", "invalid token\n");
  return reply("404 Not Found", "text/plain", "");
}

// handles the WebSocket frames received, false to close the connection
bool WebDisplay::frames(t_conn& c)
{
  while (true) {
    const string& in = c.in;
    if (in.size() < 2) return true;
    bool     fin    = (in[0] & 0x80) != 0;
    int      opcode = in[0] & 15;
    bool     masked = (in[1] & 0x80) != 0;
    uint64_t len    = in[1] & 127;
    size_t   p      = 2;
    if (len == 126) {
      if (in.size() < 4) return true;
      len = ((uint64_t)(uint8_t)in[2] << 8) | (uint8_t)in[3];
      p   = 4;
    } else if (len == 127) {
      if (in.size() < 10) return true;
      len = 0;
      for (int i = 0; i < 8; ++i) len = (len << 8) | (uint8_t)in[2 + i];
      p   = 10;
    }
    if (!masked || len > (1 << 20)) return false;
    if (in.size() < p + 4 + len) return true;
    string payload = in.substr(p + 4, (size_t)len);
    for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= in[p + (i & 3)];
    c.in.erase(0, p + 4 + (size_t)len);
    switch (opcode) {
    case 0: case 1: case 2:
      c.msg += payload;
      if (fin) { message(c.msg); c.msg.clear(); }
      break;
    case 8: return false;
    case 9: {
      string f;
      f += (char)0x8a; f += (char)payload.size(); f += payload;
      if (payload.size() < 126) sendAll(c.s, f);
      break;
    }
    default: break;
    }
  }
}

bool WebDisplay::sendAll(t_sock s, const string& d)
{
  size_t p = 0;
  while (p < d.size()) {
    int n = (int)send(s, d.data() + p, (int)min<size_t>(d.size() - p, 1 << 20), 0);
    if (n <= 0) return false;
    p += n;
  }
  return true;
}

void WebDisplay::sendFrame(int opcode, const string& payload)
{
  if (m_Client < 0) return;
  string   f;
  uint64_t n = payload.size();
  f += (char)(0x80 | opcode);
  if (n < 126) {
    f += (char)n;
  } else if (n < 65536) {
    f += (char)126; f += (char)(n >> 8); f += (char)(n & 255);
  } else {
    f += (char)127;
    for (int i = 7; i >= 0; --i) f += (char)((n >> (i * 8)) & 255);
  }
  f += payload;
  if (!sendAll(m_Conns[m_Client].s, f)) { drop(m_Client); sweep(); }
}

// -----------------------------------------------------------------------------

Display *webDisplay(int port, bool fixed_port, string& _url, string& _err)
{
  static WebDisplay d;
  if (!d.listenOn(port, fixed_port, _url, _err)) return NULL;
  return &d;
}

#else

Display *webDisplay(int, bool, string&, string& _err)
{
  _err = "not available in this build";
  return NULL;
}

#endif

// -----------------------------------------------------------------------------

// through a launcher that serves the page: the messages are frames on stdout,
// the page events are lines on stdin
class PipeDisplay : public WebView
{
public:
  void start();
  void close() override;

protected:
  bool connected() const override { return m_Connected; }
  bool wait(int timeout_ms) override;
  void sendMsg(const string& msg) override;

private:
  string m_In;
  bool   m_Eof       = false;
  bool   m_Connected = false;
  bool   m_Closed    = false;

  bool readSome();
  void lines();
  void sendFrame(const string& msg);
};

void PipeDisplay::start()
{
#if defined(_WIN32)
  _setmode(_fileno(stdin),  _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#elif !defined(__wasi__) && !defined(EMSCRIPTEN)
  signal(SIGPIPE, SIG_IGN);
#endif
  Writer w;
  w.u8(M_Page);
  w.b += page();
  sendFrame(w.b);
}

void PipeDisplay::close()
{
  if (m_Closed) return;
  sendBye();
  m_Closed    = true;
  m_Connected = false;
}

// reads what is available on stdin (waits for it), false at the end
bool PipeDisplay::readSome()
{
  char buf[4096];
#if defined(_WIN32)
  int n = _read(0, buf, sizeof(buf));
#else
  int n = (int)read(0, buf, sizeof(buf));
#endif
  if (n <= 0) { m_Eof = true; m_Connected = false; return false; }
  m_In.append(buf, n);
  return true;
}

// launcher -> module lines: page messages, "c" (a page connected), "d" (the page left)
void PipeDisplay::lines()
{
  size_t e;
  while ((e = m_In.find('\n')) != string::npos) {
    string l = m_In.substr(0, e);
    m_In.erase(0, e + 1);
    if (!l.empty() && l.back() == '\r') l.pop_back();
    if (l == "c") {
      m_Connected = true;
      m_NewClient = true;
    } else if (l == "d") {
      m_Connected = false;
    } else {
      message(l);
    }
  }
}

bool PipeDisplay::wait(int timeout_ms)
{
  if (m_Eof) return false;
  if (timeout_ms < 0) {
    readSome();
  } else {
    while (termInputPending() && readSome()) {}
  }
  lines();
  return !m_Eof;
}

// frame: u32 length, then the message
void PipeDisplay::sendFrame(const string& msg)
{
  if (m_Closed) return;
  Writer w;
  w.u32((uint32_t)msg.size());
  bool ok = fwrite(w.b.data(), 1, w.b.size(), stdout) == w.b.size()
         && fwrite(msg.data(), 1, msg.size(), stdout) == msg.size()
         && fflush(stdout) == 0;
  // the launcher is gone
  if (!ok) { m_Closed = true; m_Connected = false; }
}

void PipeDisplay::sendMsg(const string& msg)
{
  if (m_Connected) sendFrame(msg);
}

Display *webPipeDisplay()
{
  static PipeDisplay d;
  d.start();
  return &d;
}

// LLM assisted <end>
