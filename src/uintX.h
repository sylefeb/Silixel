// @sylefeb 2025-04-08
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

#include <cstdint>
#include <vector>

class uintX
{
private:
  std::vector<uint32_t> m_bits;
  uint32_t              m_size = 0; // number of bits
public:
  uintX() {}
  explicit uintX(uint32_t size) { resize(size); }
  // new bits are zeros
  void resize(uint32_t size) {
    m_bits.resize((size + 31) >> 5, 0);
    if (size & 31) { m_bits.back() &= (uint32_t(1) << (size & 31)) - 1; }
    m_size = size;
  }
  // bits out of range are ignored (set) or zeros (get)
  void set(uint32_t b, bool v) {
    if (b >= m_size) return;
    uint32_t i = b >> 5;
    if (v) m_bits[i] |=  (uint32_t(1) << (b & 31));
    else   m_bits[i] &= ~(uint32_t(1) << (b & 31));
  }
  bool get(uint32_t b) const {
    if (b >= m_size) return 0;
    return 1 == ((m_bits[b >> 5] >> (b & 31)) & 1);
  }
  uint32_t bitsize() const { return m_size; }
};
