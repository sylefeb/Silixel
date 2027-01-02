# Simulating Silice designs in the terminal

## Foreword

The Silixel Silice viewer is a way to dynamically simulate a Silice design using the Silixel simulator. 'Dynamically' here means that it can read inputs while simulating, so outputs can react. Don't expect something interactive (gate level simulation is slow but for simplest designs), but this means *input* external peripherals such as SDcard and SDRAM can be included in simulation as they react to the design outputs dynamically. The viewer has an extensible architecture such that additional peripherals are easy to add. Also, it shows eight LEDs by default, has a terminal GUI but also can serve webpages. Very useful for learning and getting started, and indeed it is used in an FPGA+Silice class.

This is a tool I have wanted to do for a long time, but time is
lacking. So I decided to resort on LLM assistance and prompted my way through it. The end result is certainly not a piece of art, but it works and is useful. Note that the project is almost entirely LLM produced, which I am not proud of.

## Everything below is an LLM produced document

`silixel_silice` simulates a blif netlist and displays the trace in the terminal:
```
silixel_silice --blif build.blif
```
The view opens on the last simulated cycle, while the simulation keeps running
in the background (shown in the title bar). `c` pauses and resumes it, `C` runs
a given number of cycles (default 1000) then pauses. With `--paused` the view
opens with the simulation paused, on the first cycle. The history (trace and logs
of the simulated devices) is kept within a memory budget, `--mem <MB>` (default 1024,
1 GB): when it is exceeded, the oldest half of the history is forgotten.

When Silice reports (`*.vio.log`, `*.fsm.log`) are found next to the blif file,
they describe the units of the design (instances, clocks, resets, inputs, outputs,
variables, FSM states and source lines, source files). Otherwise, or with
`--no-silice`, all the signals of the netlist are displayed, and their roles are
guessed from their names. `--silice` requires the reports.

**Trace file.** With `--trace <file>`, no view is opened: the design is simulated
with its devices for `--cycles <n>` cycles (default 10000), and the trace is
written in an FST file:
```
silixel_silice --blif build.blif --trace build.fst --cycles 50000
```
The trace has the units, variables and source lines of the Silice reports, or all
the signals of the netlist without reports (or with `--no-silice`). `silixel_trace`
is a simpler tool, without devices nor Silice reports.

Selecting the `lineN` (or `stateN`) signal of a unit splits the view, showing the
source line of the FSM at the cursor. Source files are expected in the parent
directory of the blif file, unless their path is listed in the Silice `*.files.log`.

| key | action |
|---|---|
| ←/→ | previous/next change of the selected signal (of the unit on a unit row) |
| Shift+←/→, h/l | previous/next cycle of the design clock |
| PgUp/PgDn, Home/End | scroll by a page, start/end of the trace |
| +/- (z/Z), 0, f | zoom in/out, default zoom (~16 cycles), fit the trace |
| ↑/↓ (k/j), Shift+↑/↓ | select a signal, page through the signals |
| Enter/Space | fold/unfold a unit |
| r, R | radix (hex, integer, binary) of the selected signal, of all signals |
| c, C | pause/resume the simulation, run a given number of cycles then pause |
| v | views of the peripherals and devices |
| Ctrl-L | query the terminal size and redraw |
| q | quit |

Signals up to 8 bits are displayed in binary by default, wider ones in hexadecimal.

**Web page.** With `--web`, the view is displayed in a web page instead of the
terminal: `silixel_silice` prints a link (`http://127.0.0.1:8080/?t=...`) to open
in a browser. The page is the same view with the same keys, sized to the browser
window (the browser zoom changes the font size); the frames of the VGA, HDMI and
OLED views are shown with their actual pixels, magnified by an integer factor.
The server only listens on 127.0.0.1, the page requires the token of the link,
and one page is connected at a time (opening the link again takes over). The port
is the first free one from 8080, or is given with `--web-port <n>`. `q` in the page,
or Ctrl-C in the terminal, quits.

**LEDs.** When the top module has a `leds` output (or `out_leds`, `led`, `o_leds` ...),
the board LEDs are shown under the title bar, lit as at the cursor (bit 0 on the right).

**Frame view.** For designs with a VGA output, `v` shows the frame at the cursor,
as a monitor would: the pixels up to the cursor, then those of the previous frame.
The video signals are found by name (`video_hs`, `video_vs`, `video_r/g/b`,
`video_clock`, or the `vga_` variants), the colors are sampled on the pixel
clock. Without a `video_clock`, the pixel clock is the slowest clock of the trace
the sync signals are registered on (e.g. a PLL output driving the VGA unit), or
the design clock. Standard modes (640x480 to 1920x1080)
are recognized from the sync pulses, otherwise the non black pixels give the
visible area. The view uses 24 bits colors.

| key | action |
|---|---|
| ←/→ | previous/next pixel |
| ↑/↓ (k/j) | same pixel on the previous/next line |
| PgUp/PgDn | same pixel in the previous/next frame |
| +/- (z/Z), 0 | zoom in/out around the beam, whole frame |
| b | show the full raster, with the blanking |
| v | back to the waves |

**HDMI.** The frame view also decodes a 4 bits top port `gpdi_dp` (or `hdmi_dp`)
= {clock, red, green, blue}, one serialized bit per sample: the port changes once
per bit, TMDS symbols LSB first. The bit period is measured on the clock channel
(bit 3, five ones then five zeros per pixel); a constant offset between the clock
channel and the data channels is fine (the symbol alignment is searched). See
[designs/hdmi_test.v](designs/hdmi_test.v) (one bit per cycle) and
[designs/hdmi_ddr_test.v](designs/hdmi_ddr_test.v) (two bits per cycle).

**Double data rate outputs.** Silixel simulates one step per posedge of the main
clock. Other clocks are register outputs, using either of their edges: no negative
edge of the main clock, no clock faster than the main one. Double data rate outputs
(HDMI, SPI clocks of the flash, PSRAM and SDRAM controllers) use the Silixel
primitive `silixel_oddr` ([synth/silixel_prims.v](synth/silixel_prims.v)), a yosys
blackbox kept in the BLIF (`read_verilog -lib silixel_prims.v`): D0 and D1 are
captured on the rising edge of C, Q outputs D0 while C is high, then D1 while C is
low (ECP5 `ODDRX1F` convention). It is simulated as two registers and a mux, for any
clock C; the low half of the main clock cycle is simulated when some logic reads the
main clock. A clock produced by a gate (e.g. gated by the main clock) or by a BRAM
is not supported (error).

**Devices.** Some devices are simulated with the design: they read its outputs
and set its inputs at each half cycle. A device is active when its pins are found
on the top module:
- SPI flash (W25Q128 like, 16MB, read only): `sf_clk`, `sf_csn`, and either
  `sf_mosi`/`sf_miso` or the split QSPI pins `sf_io_o`, `sf_io_i` (4 bits, also
  per bit `sf_io0_o` ..., or with the `inout_` prefix of Silice split inouts).
  Commands: 0x03, 0x0B, 0x6B, 0xEB (with continuous read), 0xAB, 0x9F, 0x05,
  0x66/0x99; writes and erases are ignored.
- QSPI PSRAM (APS6404 like, 8MB): same pins with the `ram_` prefix. Commands:
  0x35/0xF5 (QPI mode), 0x03, 0x0B, 0xEB, 0x02, 0x38, 0x66/0x99, 0x9F.

`--flash <file>[@<offset>]` and `--psram <file>[@<offset>]` give the initial
content of the memories (zeros otherwise). The SPI clock is expected from a
`silixel_oddr` (see [designs/spiflash_test.v](designs/spiflash_test.v) and
[designs/psram_test.v](designs/psram_test.v)), or from a register. The view of a
device lists its transactions, Enter moves the cursor to the selected one.

**SDRAM.** An SDRAM (16 bits: 64MB, 4 banks of 8192 rows of 1024 columns) is
simulated with the pins of the Silice verilator board: `sdram_clock` (or
`sdram_clk`), `sdram_cs`, `sdram_ras`, `sdram_cas`, `sdram_we` (active low, also
`sdram_csn` ...), `sdram_ba`, `sdram_a`, `sdram_dqm` and the split data bus
`sdram_dq_o`, `sdram_dq_i` (8, 16, 32 or 64 bits), `sdram_dq_en` or `sdram_dq_oe`
(one bit, or one per data bit). Byte addresses
are those of the Silice controllers (bank above the row, above the column, see
[designs/sdram_test.v](designs/sdram_test.v)). `--sdram <file>[@<offset>]` gives
the initial content (the offset is a multiple of the row size). Its view is a hex
dump of the memory as it is at the cursor: bytes written in yellow, bytes read in
green, bright for the burst at the cursor. ↑↓ PgUp/PgDn Home/End scroll, ←/→ move
the cursor to the previous/next burst, `a` goes to an address, `f` follows the
cursor again.

The SDRAM model is the one of the Silice verilator framework, by Frederic Requin,
under the **GPLv3** (see [src/sdr_sdram](src/sdr_sdram/README.md)): a
`silixel_silice` built with it is covered by the GPLv3. To build silixel without
it (BSD only), configure with `cmake -DSILIXEL_SDRAM=OFF`.

**UART.** A UART is simulated with the pins `uart_tx` and `uart_rx` (also
`out_uart_tx`/`in_uart_rx`, `uart_txd`/`uart_rxd`, `ftdi_rxd`/`ftdi_txd`). It
receives the bytes sent by the design on `uart_tx` (8N1, LSB first). The bit
period is the shortest pulse seen on the line (the bytes are decoded again when a
shorter one appears), or is given with `--uart <cycles>`, in cycles of the design
clock (clock frequency / baud rate). `uart_rx` is held idle (high): sending to the
design is not supported yet. The view shows the text received at the cursor, the
bytes received later dimmed, the last byte highlighted; control and non ASCII
bytes are shown as `<xx>`, framing errors in red.

| key | action |
|---|---|
| ←/→ | cursor to the previous/next byte |
| ↑/↓ (k/j), PgUp/PgDn | scroll |
| Home/End | cursor to the first/last byte |
| f | follow the cursor again |
| x | hex dump / text |

**SD card.** An SD card in SPI mode is simulated with the pins `sd_clk`, `sd_csn`,
`sd_mosi` and `sd_miso` (also `sd_sck`, `sd_cs_n`, `sd_di`, `sd_do`), as used by the
Silice SD card controller (`projects/common/sdcard.si`). The card is SDHC:
the addresses are sector indices. Commands: CMD0, CMD8, CMD55/ACMD41 (the card is
ready at once), CMD58, CMD16, CMD59, CMD17 (single block read, with its CRC16) and
CMD24 (single block write); others answer illegal command. MOSI is sampled on the
rising edges of `sd_clk`, MISO changes on the falling edges, and the commands
are framed by their start bit. `--sdcard <file>` gives the image of the card
(its size, rounded up to a sector); without it the card is blank (1GB of zeros).
The image file is never modified: written sectors are kept in memory. The view
lists the commands (Enter moves the cursor to the selected one), with the
sector read or written by the selected command below (`d`/`D` scroll it). See
[designs/sdcard_test.v](designs/sdcard_test.v).

**WASI build.** A WASI module cannot configure the terminal. The host has to set
raw mode (and on Windows enable VT sequences) around the module, for instance
in the Python launcher:
```python
import os, sys, shutil, contextlib

@contextlib.contextmanager
def raw_terminal():
    """raw keyboard input and VT sequences while the viewer runs"""
    if not (sys.stdin.isatty() and sys.stdout.isatty()):
        yield
        return
    size = shutil.get_terminal_size()  # fallback, the viewer queries the terminal
    os.environ.setdefault("COLUMNS", str(size.columns))
    os.environ.setdefault("LINES", str(size.lines))
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes
        k32 = ctypes.windll.kernel32
        h_in, h_out = k32.GetStdHandle(-10), k32.GetStdHandle(-11)
        in_mode, out_mode = wintypes.DWORD(), wintypes.DWORD()
        k32.GetConsoleMode(h_in, ctypes.byref(in_mode))
        k32.GetConsoleMode(h_out, ctypes.byref(out_mode))
        out_cp = k32.GetConsoleOutputCP()
        # no line input, echo and ctrl-C processing, VT input; VT output
        k32.SetConsoleMode(h_in, (in_mode.value & ~0x7) | 0x200)
        k32.SetConsoleMode(h_out, out_mode.value | 0x5)
        k32.SetConsoleOutputCP(65001)
        try:
            yield
        finally:
            k32.SetConsoleMode(h_in, in_mode.value)
            k32.SetConsoleMode(h_out, out_mode.value)
            k32.SetConsoleOutputCP(out_cp)
    else:
        import termios, tty
        fd = sys.stdin.fileno()
        saved = termios.tcgetattr(fd)
        tty.setraw(fd)
        try:
            yield
        finally:
            termios.tcsetattr(fd, termios.TCSAFLUSH, saved)

# e.g. in the yowasp-silixel entry point
#   with raw_terminal():
#       return run_wasm(__package__, "silixel_silice.wasm", ...)
```
The viewer obtains the terminal size from a cursor position report (it falls back
to `COLUMNS`/`LINES`, or `--size <w>x<h>`). Bare Esc is not used as a key since
there are no timed reads under WASI. A key stops a run only where the runtime
supports `poll()` on the standard input, otherwise runs go to completion.

A WASI module cannot listen on a socket, so under WASI `--web` goes through the
launcher (`yowasp-silixel-silice --web`, see the `yowasp_silixel` package). The
launcher runs the module with `--web-pipe` in a child process, and serves the page
and its WebSocket itself, with the same rules as `--web`. The module keeps the
view: on stdout it sends frames (`u32` length, little endian, then the message
the WebSocket carries), the first one being the page (type 4, then the HTML); on
stdin it reads one line per event: the page messages (`k <key>`,
`s <cols> <rows> <cell_w> <cell_h>`), `c` when a page connects (full redraw) and
`d` when it leaves. stderr is unchanged. `--web-pipe` also works natively, which
is how the launcher is tested. The launcher adds `--web-https`, which serves the
page over https with a self-signed certificate (for browsers that refuse http).
