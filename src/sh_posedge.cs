// @sylefeb 2021-01-04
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

layout(local_size_x = 128, local_size_y = 1) in;

coherent layout(std430, binding = 2) buffer Buf2 { uint outputs[];  };
readonly layout(std430, binding = 6) buffer Buf6 { int  clocking[]; };

uniform uint num;
uniform int  force_clocks;

ivec3 decodeClocking(int clking)
{
  int is_clock = clking&1;
  clking       = (clking >> 1); // signed r-shift defined in GLSL
  int neg      = clking&1;
  clking       = (clking >> 1);
  int clklut   = clking;
  return ivec3(is_clock,clklut,neg);
}

void main()
{
  if (gl_GlobalInvocationID.x < num)
  {
    uint  lut_id  = gl_GlobalInvocationID.x;
    // check whether on a clock edge
    ivec3 clking  = decodeClocking(clocking[lut_id]);
    ivec3 current = clking;
    bool  on_edge = false;
    while (current.y > -1) {
      uint d =  outputs[current.y]      & 1u;
      uint q = (outputs[current.y]>>1u) & 1u;
      if (((current.z==1) && (d==0u) && (q==1u)) 
      ||  ((current.z==0) && (d==1u) && (q==0u))) { // on edge
        current = decodeClocking(clocking[current.y]);
        if (current.y == -1) { // reached external clock
          on_edge = true; break;
        }
      } else {
        break; // not on edge
      }
    }
    if (on_edge || (force_clocks != 0)) {
      // update Q output from D, but only if their values differ.
      uint outv = outputs[lut_id];
      if ((outv & 1u) != ((outv>>1u) & 1u)) { // D != Q
        if ((outv & 1u) == 1u) {
          outv = 3u;
        } else {
          outv = 0u;
        }
      }
      if (clking.x == 0) {
        // not a clock, update directly
        outputs[lut_id]  = outv;
      } else {
        // postponed update to not perturb clock edge checks
        outputs[lut_id] |= ((outv | 4u) << 16);
        //                          ^^ tags an update occured            
      }
    }
  }
}
