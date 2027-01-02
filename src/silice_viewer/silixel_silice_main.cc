// @sylefeb, silixel_silice, interactive simulation and terminal viewer of Silice designs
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
// --------------------------------------------------------------

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <memory>
#include <string>

using namespace std;

#include "viewer_trace.h"
#include "viewer_sim.h"
#include "viewer_silice.h"
#include "viewer_term.h"
#include "viewer_ui.h"
#include "viewer_oled.h"
#include "viewer_web.h"

// LLM assisted <start>

void printUsage()
{
  fprintf(stderr,
    "usage: silixel_silice --blif <file> [options]\n"
    "\n"
    "Simulates a blif netlist and displays the trace in the terminal. The simulation\n"
    "keeps running in the background: press c to pause/resume it, C to run a given\n"
    "number of cycles and pause. When the history (trace and device logs) exceeds the\n"
    "memory budget (--mem), its oldest half is forgotten.\n"
    "\n"
    "Press v to cycle through the views of the peripherals found on the ports of the\n"
    "top module (VGA: video_hs, video_r/g/b; HDMI: gpdi_dp; OLED: oled_clk, oled_mosi,\n"
    "oled_dc, ...).\n"
    "\n"
    "A SPI flash (sf_clk, sf_csn, sf_mosi/sf_miso or sf_io_o/sf_io_i) and a QSPI PSRAM\n"
    "(ram_clk, ram_csn, ram_io_o/ram_io_i) are simulated with the design when their\n"
    "pins are found; their views list the transactions.\n"
#ifdef SILIXEL_SDRAM
    "An SDRAM (sdram_clock, sdram_cs, sdram_ras, sdram_cas, sdram_we, sdram_ba, sdram_a,\n"
    "sdram_dqm, sdram_dq_o/sdram_dq_i/sdram_dq_en) is simulated as well; its view shows\n"
    "the memory at the cursor, writes in yellow and reads in green.\n"
#endif
    "A UART (uart_tx, uart_rx) receives the bytes sent by the design (8N1, bit period\n"
    "detected or --uart), its view shows the text; uart_rx is held idle.\n"
    "An SD card in SPI mode (sd_clk, sd_csn, sd_mosi, sd_miso) reads its sectors from\n"
    "the --sdcard image, writes are kept in memory; its view lists the commands.\n"
    "\n"
    "options:\n"
    "  --blif <file>    blif netlist to simulate (required)\n"
    "  --silice         Silice design: shows the units, variables and source lines\n"
    "                   using the Silice reports (*.vio.log, *.fsm.log) found next\n"
    "                   to the blif file (default when there are such reports)\n"
    "  --no-silice      any design: shows all the signals of the netlist\n"
      "  --paused         opens the view with the simulation paused, on the first cycle\n"
    "  --mem <MB>       memory budget of the history, the oldest half is forgotten\n"
    "                   when it is exceeded (default: 1024)\n"
    "  --trace <file>   no view: writes the trace in this FST file, then exits (the\n"
    "                   devices are simulated as well)\n"
    "  --cycles <n>     number of cycles written by --trace (default: 10000)\n"
    "  --size <w>x<h>   terminal size, when it cannot be queried\n"
    "  --web            displays the view in a web page instead of the terminal,\n"
    "                   served on 127.0.0.1 (open the printed link in a browser)\n"
    "  --web-port <n>   port of the web page (default: first free port from 8080)\n"
    "  --oled <chip>[:<w>x<h>]\n"
    "                   OLED screen (default: guessed from the trace), chips: ssd1351,\n"
    "                   ssd1331, st7789, ili9341 (e.g. --oled st7789:240x240)\n"
    "  --flash <file>[@<offset>]\n"
    "                   initial content of the SPI flash (default: zeros)\n"
    "  --psram <file>[@<offset>]\n"
    "                   initial content of the PSRAM (default: zeros)\n"
#ifdef SILIXEL_SDRAM
    "  --sdram <file>[@<offset>]\n"
    "                   initial content of the SDRAM (default: zeros)\n"
#endif
    "  --sdcard <file>  image of the SD card, never modified (default: blank 1GB card)\n"
    "  --uart <cycles>  UART bit period, in cycles of the design clock (default:\n"
    "                   the shortest pulse on uart_tx)\n"
    "  -h, --help       displays this help\n");
}

// display size: given, queried, from the environment, or 80x24
void displaySize(Display& disp, TermScreen& scr, int fixed_w, int fixed_h, int& _w, int& _h)
{
  if (fixed_w > 0 && fixed_h > 0) {
    _w = fixed_w; _h = fixed_h;
    return;
  }
  if (disp.querySize(scr, _w, _h)) return;
  const char *cols  = getenv("COLUMNS");
  const char *lines = getenv("LINES");
  _w = cols  ? atoi(cols)  : 0;
  _h = lines ? atoi(lines) : 0;
  if (_w <= 0) _w = 80;
  if (_h <= 0) _h = 24;
}

// simulates for about a frame, at most max_n cycles if > 0, returns the number of cycles
int runSlice(ViewerSim& sim, int64_t max_n)
{
  const int chunk = 64;
  auto t0   = chrono::steady_clock::now();
  int  done = 0;
  do {
    int n = max_n > 0 ? (int)min<int64_t>(chunk, max_n - done) : chunk;
    sim.run(n);
    done += n;
  } while ((max_n <= 0 || done < max_n) && chrono::steady_clock::now() - t0 < chrono::milliseconds(40));
  return done;
}

// simulates without a view, writing the trace in the FST file of the tracer
void traceToFile(ViewerSim& sim, int num_cycles, uint64_t mem_budget)
{
  sim.trace();
  const int chunk   = 1024;
  int       percent = 0;
  while (sim.cycle() < num_cycles) {
    sim.run(min(chunk, num_cycles - sim.cycle()));
    // the logs of the devices are not displayed
    if (sim.historyBytes() > mem_budget) sim.forget((uint64_t)sim.cycle() << 1);
    int p = (int)((int64_t)sim.cycle() * 10 / num_cycles) * 10;
    if (p > percent) {
      percent = p;
      fprintf(stderr, "%3d%% (%d cycles)\n", percent, sim.cycle());
    }
  }
}

int main(int argc, const char **argv)
{
  string blif_path;
  int    silice   = -1; // -1: Silice design if there are Silice reports
  int    mem_mb   = 1024;
  bool   paused   = false;
  int    fixed_w  = 0, fixed_h = 0;
  bool   web      = false;
  int    web_port = 0;  // 0: first free port from 8080
  bool   web_pipe = false;
  string trace_path;     // writes this FST file instead of opening the view
  int    num_cycles = 0; // cycles in this file, 0: not given
  t_periph_options opts;
  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      printUsage();
      return 0;
    } else if (strcmp(argv[i], "--blif") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--blif expects a parameter (string, file to load)\n");
        return 1;
      }
      blif_path = argv[++i];
    } else if (strcmp(argv[i], "--silice") == 0) {
      silice = 1;
    } else if (strcmp(argv[i], "--no-silice") == 0) {
      silice = 0;
    } else if (strcmp(argv[i], "--paused") == 0) {
      paused = true;
    } else if (strcmp(argv[i], "--mem") == 0) {
      if (i + 1 == argc || atoi(argv[i + 1]) <= 0) {
        fprintf(stderr, "--mem expects a parameter (integer > 0, memory budget in MB)\n");
        return 1;
      }
      mem_mb = atoi(argv[++i]);
    } else if (strcmp(argv[i], "--trace") == 0) {
      if (i + 1 == argc || argv[i + 1][0] == '\0' || strncmp(argv[i + 1], "--", 2) == 0) {
        fprintf(stderr, "--trace expects a parameter (string, FST file to write)\n");
        return 1;
      }
      trace_path = argv[++i];
    } else if (strcmp(argv[i], "--cycles") == 0) {
      // (two time steps per cycle, in an int)
      char *end = NULL;
      long  n   = i + 1 == argc ? 0 : strtol(argv[i + 1], &end, 10);
      if (n <= 0 || n > 1000000000 || *end != '\0') {
        fprintf(stderr, "--cycles expects a parameter (integer, 1 to 1000000000, cycles to trace)\n");
        return 1;
      }
      num_cycles = (int)n;
      ++i;
    } else if (strcmp(argv[i], "--size") == 0) {
      if (i + 1 == argc || sscanf(argv[i + 1], "%dx%d", &fixed_w, &fixed_h) != 2) {
        fprintf(stderr, "--size expects a parameter (<width>x<height>, e.g. 120x40)\n");
        return 1;
      }
      ++i;
    } else if (strcmp(argv[i], "--web") == 0) {
      web = true;
    } else if (strcmp(argv[i], "--web-port") == 0) {
      if (i + 1 == argc || atoi(argv[i + 1]) <= 0 || atoi(argv[i + 1]) > 65535) {
        fprintf(stderr, "--web-port expects a parameter (integer, 1 to 65535)\n");
        return 1;
      }
      web_port = atoi(argv[++i]);
      web      = true;
    } else if (strcmp(argv[i], "--web-pipe") == 0) {
      // page served by a launcher (not in the usage, see webPipeDisplay)
      web_pipe = true;
    } else if (strcmp(argv[i], "--oled") == 0) {
      t_oled_variant v;
      string         err;
      if (i + 1 == argc) {
        fprintf(stderr, "--oled expects a parameter (<chip>[:<width>x<height>], e.g. ssd1351:128x128)\n");
        return 1;
      }
      if (!parseOledVariant(argv[i + 1], v, err)) {
        fprintf(stderr, "--oled: %s\n", err.c_str());
        return 1;
      }
      opts.oled = argv[++i];
    } else if (strcmp(argv[i], "--uart") == 0) {
      if (i + 1 == argc || atof(argv[i + 1]) <= 0) {
        fprintf(stderr, "--uart expects a parameter (number > 0, cycles per bit)\n");
        return 1;
      }
      opts.uart_period = atof(argv[++i]);
    } else if (strcmp(argv[i], "--sdcard") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--sdcard expects a parameter (<file>)\n");
        return 1;
      }
      opts.sdcard = argv[++i];
    } else if (strcmp(argv[i], "--flash") == 0 || strcmp(argv[i], "--psram") == 0
            || strcmp(argv[i], "--sdram") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "%s expects a parameter (<file>[@<offset>])\n", argv[i]);
        return 1;
      }
#ifndef SILIXEL_SDRAM
      if (argv[i][2] == 's') {
        fprintf(stderr, "--sdram: built without the SDRAM device (SILIXEL_SDRAM=OFF)\n");
        return 1;
      }
#endif
      string& spec = argv[i][2] == 'f' ? opts.flash : (argv[i][2] == 'p' ? opts.psram : opts.sdram);
      spec = argv[++i];
    } else {
      fprintf(stderr, "unknown option '%s'\n\n", argv[i]);
      printUsage();
      return 1;
    }
  }
  if (trace_path.empty() && num_cycles > 0) {
    fprintf(stderr, "--cycles is only used with --trace\n");
    return 1;
  }
  if (!trace_path.empty() && (web || web_pipe || paused)) {
    fprintf(stderr, "--trace opens no view, it cannot be used with --web or --paused\n");
    return 1;
  }
  if (web && !web_pipe && !webAvailable()) {
#if defined(__wasi__)
    fprintf(stderr, "--web: not available in a WASI module, run it through the YoWASP launcher (yowasp-silixel-silice --web)\n");
#else
    fprintf(stderr, "--web: not available in this build\n");
#endif
    return 1;
  }
  if (blif_path.empty()) {
    fprintf(stderr, "no blif file on input (give one with --blif <filename>)\n\n");
    printUsage();
    return 1;
  }
  {
    FILE *f = fopen(blif_path.c_str(), "rb");
    if (f == NULL) {
      fprintf(stderr, "<error> cannot open input blif file %s\n", blif_path.c_str());
      return 1;
    }
    fclose(f);
  }
  if (silice < 0) {
    vector<string> reports;
    silice = findSiliceReports(blif_path, reports) ? 1 : 0;
    fprintf(stderr, silice ? "Silice reports found, Silice design (--no-silice to show all signals)\n"
                           : "no Silice report found, showing all signals\n");
  }

  /// simulate
  // (the trace and the tracer outlive the simulation)
  uint64_t  mem_budget = (uint64_t)mem_mb << 20;
  t_trace   trace;
  unique_ptr<Tracer> tracer;
  if (trace_path.empty()) {
    tracer.reset(new LiveTracer(trace, blif_path));
  } else {
    tracer.reset(new FstTracer(trace_path));
  }
  ViewerSim sim(silice != 0, tracer.get());
  sim.load(blif_path, opts);
  if (!trace_path.empty()) {
    traceToFile(sim, num_cycles > 0 ? num_cycles : 10000, mem_budget);
    tracer.reset(); // closes the file
    fprintf(stderr, "trace written in %s\n", trace_path.c_str());
    return 0;
  }
  sim.trace();
  sim.describe(trace);
  // a few cycles before the view opens: source files, clock edges for the zoom
  sim.run(64);
  finalizeTrace(trace);
  if (trace.vars.empty()) {
    fprintf(stderr, "<error> no signal in the design '%s'\n", blif_path.c_str());
    return 1;
  }

  /// interactive view
  static Display *disp = &terminalDisplay();
  if (web_pipe) {
    disp = webPipeDisplay();
    fixed_w = fixed_h = 0;
  } else if (web) {
    string url, err;
    disp = webDisplay(web_port > 0 ? web_port : 8080, web_port > 0, url, err);
    if (disp == NULL) {
      fprintf(stderr, "<error> --web: %s\n", err.c_str());
      return 1;
    }
    // the page sets the size
    fixed_w = fixed_h = 0;
    bool styled = termStyledOutput();
    printf("\n\n%sOpen Silixel at this URL: %s%s\n(q in the page or Ctrl-C to quit)\n\n\n",
           styled ? "\x1b[1;97m" : "", url.c_str(), styled ? "\x1b[0m" : "");
    fflush(stdout);
  }
  disp->open();
  atexit([]() { disp->close(); });
  TermScreen scr;
  int w, h;
  displaySize(*disp, scr, fixed_w, fixed_h, w, h);
  scr.resize(w, h);
  Viewer viewer(trace, opts);
  viewer.startRun(1000, sim.cycle(), mem_budget, paused);
  {
    vector<unique_ptr<Peripheral> > views;
    sim.views(views);
    for (auto& v : views) viewer.addPeripheral(move(v));
  }
  while (true) {
    viewer.draw(scr);
    disp->flush(scr);
    // the simulation runs between keys
    if (viewer.runLeft() != 0 && !disp->keyPending()) {
      int n = runSlice(sim, viewer.runLeft());
      // over the memory budget: forgets the oldest half of the history
      if (traceBytes(trace) + sim.historyBytes() > mem_budget) {
        uint64_t t = halfTime(trace);
        viewer.forget(t);
        forgetTrace(trace, t);
        sim.forget(t);
        viewer.forgot();
      }
      viewer.ran(n, sim.cycle(), traceBytes(trace) + sim.historyBytes());
      continue;
    }
    int k = disp->key();
    if (k == K_EOF) break;
    if (k == K_Resize || k == 12 /*ctrl-L*/) {
      displaySize(*disp, scr, fixed_w, fixed_h, w, h);
      scr.resize(w, h);
      continue;
    }
    if (!viewer.key(k)) break;
  }
  disp->close();
  return 0;
}

// LLM assisted <end>
