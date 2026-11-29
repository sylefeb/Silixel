# SDRAM model (GPLv3)

`sdr_sdram.cpp` and `sdr_sdram.h` are the SDRAM C++ model by Frederic Requin,
from the MCC216 project and [fpga_1943](https://github.com/fredrequin/fpga_1943),
as included in the [Silice](https://github.com/sylefeb/Silice) verilator framework
(`frameworks/verilator`, branch `draft`, commit `dba4e1868357d151fbf4bd222e5808cbd944c200`). The
files are copied unmodified.

They are distributed under the GNU General Public License version 3 or later
(see [LICENSE_GPLv3](LICENSE_GPLv3)), unlike the rest of silixel (BSD 3-Clause).
`silixel_silice` uses the model for its SDRAM device: a `silixel_silice` binary
built with it is covered by the GPLv3.

`verilated.h` is not part of the model: it is a silixel header defining the
Verilator integer types used by the model, so that it builds without Verilator.

To build without the model (and without the SDRAM device):
```
cmake -DSILIXEL_SDRAM=OFF ...
```
