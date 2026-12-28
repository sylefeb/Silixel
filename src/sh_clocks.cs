// @sylefeb 2026-11-05
// LLM assisted (reviewed and rewritten for clarity)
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

#version 430

layout(local_size_x = 1, local_size_y = 1) in;

coherent layout(std430, binding = 2) buffer Buf2 { uint  outputs[]; };
readonly layout(std430, binding = 7) buffer Buf7 { ivec4 clocks []; }; // src, src_domain, inverted, q_domain
coherent layout(std430, binding = 8) buffer Buf8 { uint  state  []; }; // fired, prev

uniform uint num_clocks;

// determines which clock domains fire at this posedge of the main clock
// (before any Q update, so on a q_domain D=1, Q=0 indicates a clock posedge)
// see also simulClocks_cpu
void main()
{
  state[0] = 1u;
  for (uint d = 1u; d < num_clocks; ++d) {
    ivec4 c     = clocks[d];
    uint  src   = uint(c.x);
    uint  level = c.z != 0 ? 0u : 1u;
    uint  fired;
    if (c.w != 0) {
      // check whether the source register will get to the active level
      uint o = outputs[src >> 1u];
      fired  = (state[uint(c.y) << 1u] != 0u && (o & 1u) == level
            && ((o >> 1u) & 1u) != level) ? 1u : 0u;
    } else {
      // check whether the source signal will get to the active level
      // prev in state[(d << 1u) + 1u] tracks the previous status as
      // the clock is combinational (!)
      uint v = (outputs[src >> 1u] >> (src & 1u)) & 1u;
      fired  = (state[(d << 1u) + 1u] == 1u - level && v == level) ? 1u : 0u;
      state[(d << 1u) + 1u] = v;
    }
    state[d << 1u] = fired;
  }
}
