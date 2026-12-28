// @sylefeb 2022-01-04
// LLM assisted reorg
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

#include <LibSL.h>

#include <cstdlib>
#include <cstdio>
#include <vector>
#include <fstream>
#include <iostream>
#include <limits>
#include <algorithm>
#include <string>
#include <sstream>

using namespace std;

#include "session.h"
#include "fstapi/fstapi.h"

// -----------------------------------------------------------------------------

// writes the Silice description of the trace
void writesiliceInfo(string path, const string& text)
{
  FILE *f = fopen(path.c_str(), "wb");
  if (f == NULL) {
    fprintf(stderr, "<error> cannot open '%s' for writing\n", path.c_str());
    exit(1);
  }
  fwrite(text.data(), 1, text.size(), f);
  fclose(f);
}

// -----------------------------------------------------------------------------

const char *c_ClockAnim[] = {
"       _____  \n",
" _____/     \\  ",
"      _____   \n",
" ____/     \\_  ",
"     _____    \n",
" ___/     \\__  ",
"    _____     \n",
" __/     \\___  ",
"   _____      \n",
" _/     \\____  ",
"  _____       \n",
" /     \\_____  ",
" _____        \n",
"      \\_____/  ",
" ____       _ \n",
"     \\_____/   ",
" ___       __ \n",
"    \\_____/    ",
" __       ___ \n",
"   \\_____/     ",
" _       ____ \n",
"  \\_____/      ",
"        _____ \n",
" \\_____/       ",
};

void printUsage()
{
  fprintf(stderr,
    "usage: silixel_trace --blif <file> [options]\n"
    "\n"
    "Simulates a blif netlist on the CPU and writes the trace to ./trace.fst\n"
    "\n"
    "options:\n"
    "  --blif <file>    blif netlist to simulate (required)\n"
    "  --cycles <n>     number of cycles to simulate, -1 for no limit (default: 10000)\n"
    "  --silice         Silice design: traces the variables and lines of the units\n"
    "                   using the Silice reports (*.vio.log, *.fsm.log) found next\n"
    "                   to the blif file\n"
    "  -h, --help       displays this help\n");
}

int main(int argc,const char **argv)
{
  bool silice_design = false;
  int num_cycles = 10000;
  const char *blif_path = "";

  fprintf(stderr, "<<<====----- Silixel v1.0 by @sylefeb -----====>>>\n");

  /// parse options
  int i = 1;
  while (i < argc) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      printUsage();
      exit(0);
    } else if (strcmp(argv[i], "--silice") == 0) {
      silice_design = true;
      ++i;
    } else if (strcmp(argv[i], "--cycles") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--cycles expects a parameter (integer, number of cycles to simulate)\n");
        exit(1);
      }
      ++i;
      num_cycles = atoi(argv[i]);
      ++i;
    } else if (strcmp(argv[i], "--blif") == 0) {
      if (i + 1 == argc) {
        fprintf(stderr, "--blif expects a parameter (string, file to load)\n");
        exit(1);
      }
      ++i;
      blif_path = argv[i];
      ++i;
    } else { ++i; }
  }

  if (blif_path[0] == 0) {
    fprintf(stderr, "no blif file on input (give one with --blif <filename>)\n\n");
    printUsage();
    exit(1);
  }

  /// checks
  {
    FILE *f = 0;
    fopen_s(&f, blif_path, "rb");
    if (f == NULL) {
      fprintf(stderr, "<error> cannot open input blif file %s\n", blif_path);
      exit(1);
    } else {
      fclose(f);
    }
  }

  /// load up design, select the traced signals
  Session session;
  session.load(blif_path, silice_design);

  LibSL::CppHelpers::Console::clear();
  LibSL::CppHelpers::Console::pushCursor();
  fprintf(stderr, "       _____\n");
  fprintf(stderr, " init_/       ");

  // FST trace
  fstWriterContext *fst = fstWriterCreate("./trace.fst", 1);
  if (fst == NULL) {
    fprintf(stderr,"cannot open trace.fst for writing\n");
    exit(1);
  }
  fstWriterSetTimescale(fst, 1);
  FstTraceOut out(fst);
  session.trace(out);
  if (silice_design) {
    // -> Silice description of the trace
    writesiliceInfo("./trace.fst.silice", session.siliceInfo());
  } else {
    // a description from a previous run would not match this trace
    remove("./trace.fst.silice");
  }

  LibSL::CppHelpers::Console::popCursor();
  LibSL::CppHelpers::Console::pushCursor();

  int anim = 0;
  Every ev(100);

  int cycles = 0;
  while (num_cycles == -1 || cycles < num_cycles) {

    session.step(out);

    // (the timer is only checked every 1024 cycles, reading the time is slow under WASI)
    int console_out = ((cycles & 1023) == 0 && ev.expired()) || (cycles == num_cycles-1);

    if (console_out) {
      LibSL::CppHelpers::Console::popCursor();
      LibSL::CppHelpers::Console::pushCursor();
      int a = anim % 12;
      fprintf(stderr, c_ClockAnim[a * 2 + 0]);
      fprintf(stderr, c_ClockAnim[a * 2 + 1]);
      ++anim;
      if (num_cycles > -1) {
        fprintf(stderr, " (%7d cycles, %3d%% completed)\n", cycles, 100 * cycles / num_cycles);
      } else {
        fprintf(stderr, "\n");
      }
      // print watches
      const int max_display = 16;
      int num_display = 0;
      for (const auto& g : session.watchGroups()) {
        if (silice_design || num_display >= max_display) break;
        fprintf(stderr, "%-40s %s (%s)\n", g.first->base_name.c_str(), g.value->c_str(), g.first->name.c_str());
        ++num_display;
      }
    }

    ++cycles;
    // Sleep(500); /// slow down on purpose
  }

  fstWriterClose(fst);

  fprintf(stderr, "\n\noutput: trace.fst\n\n");

	return 0;
}

// -----------------------------------------------------------------------------
