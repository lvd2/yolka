# AY-3-8910 / YM2149 emulator on ESP32 (built-in DAC), controlled over UART

A classic ESP32 emulates the General Instrument AY-3-8910/8912 PSG (and the Yamaha
YM2149) with [ayumi](https://github.com/true-grue/ayumi). It takes register writes
over UART from a host (an STM32, or a PC through a USB-UART adapter) and plays
stereo audio through the ESP32's built-in 8-bit DACs on GPIO25/GPIO26.

```
 host (STM32 / PC)              ESP32 core 0                          ESP32 core 1
 ─────────────────      ──────────────────────────────       ────────────────────────────────────
 ay_link / ay_host ──►  UART2 ISR → uart_rx_task               audio_task (prio max-2)
   0xAA|CMD|LEN|..|CRC    ay_proto parser (resync)               every 128 frames:
                          ay_cmd: frame → events ──► SPSC ──►      ay_engine: apply due events
                          RESET word, CONFIG seqlock  ring         ayumi (float) → DC removal
                          PING → status reply                       volume/fade → noise-shaped u8
                                                                   dac_continuous_write (DMA, I2S0)
                                                                        │
                                                          GPIO25 (L) ◄──┤ DAC_CHAN_0
                                                          GPIO26 (R) ◄──┘ DAC_CHAN_1
```

## Contents

| Path | What |
|------|------|
| `main/` | ESP32 firmware: tasks, engine, synth glue, Kconfig |
| `components/ayumi/` | ayumi by Peter Sovietov, vendored (MIT, `LICENSE` kept), float build |
| `components/ay_proto/` | protocol: CRC, framing, parser with resync, status codec (portable C99), plus PC unit tests |
| `stm32/ay_link/` | portable C99 sender library for the host MCU |
| `stm32/examples/stm32_hal/` | STM32 HAL examples: DMA double-buffer UART, 50 Hz timer player, demo dump |
| `tools/ay_host.py` | PC tool: ping, tone, play YM, demo, interactive regs, export to C |
| `test_host/` | PC tests of the device code (engine, synth, quantiser), plus a device simulator |

## Wiring

### ESP32 ↔ STM32 (both 3.3 V, no level shifting)

| ESP32 | | STM32 |
|-------|---|-------|
| GPIO16 (UART2 RX) | ← | USART TX (e.g. PA2 = USART2_TX) |
| GPIO17 (UART2 TX) | → | USART RX (e.g. PA3 = USART2_RX) |
| GND | — | GND |

8N1, 921600 baud by default (`menuconfig → AY-3-8910 emulator → Host link`).
115200 is enough for 50 Hz FRAME playback (19 bytes = 1.65 ms per frame). The ESP32
enables its internal pull-up on RX, so an unplugged host doesn't produce garbage.

For the PC, use a 3.3 V USB-UART adapter (CP2102, FT232, CH340) wired the same
way. Never connect 5 V TTL to the ESP32.

### Audio output: one stage per channel (GPIO25 = left, GPIO26 = right)

```
 GPIO25 ──[ 1 kΩ ]──┬──────────||──────────┬───────────► to line input / amplifier
                    │        10 µF         │
                  10 nF    (+ toward      [10 kΩ log pot, or a divider,
                    │      the ESP32)       wiper = output]
 GND ───────────────┴──────────────────────┴───────────► GND
```

- **1 kΩ + 10 nF**: first-order low-pass at f = 1/(2π·1k·10n) ≈ 16 kHz. It removes the
  DAC's 44.1 kHz staircase steps and most of the shaped quantisation noise.
- **10 µF coupling cap** (electrolytic, + toward the ESP32; or 10 µF film/ceramic):
  blocks the 1.65 V DC that mid-scale sits at. With a 10 kΩ load its high-pass corner
  is 1.6 Hz.
- **Pot or divider**: full scale is about 3.1 V p-p (≈1.1 V RMS for a sine), a bit hot
  for consumer line level (0.9 V p-p for −10 dBV). A 10 kΩ pot, or e.g. 10 kΩ / 3.3 kΩ,
  brings it down.
- The DAC output is high-impedance and weak. **It cannot drive headphones or a
  speaker.** Feed a line input or an amplifier, e.g. a PAM8403 board (3 W stereo, 5 V)
  for small speakers, or a headphone amp.
- The firmware ramps the DAC 0 V → 1.65 V (raised cosine, 300 ms) at power-up and back
  at shutdown, so the coupling cap charges slowly and there is no thump. A RESET or a
  chip/stereo change fades the audio out and back in over 5 ms.

## Build and flash (ESP-IDF v5.x)

Checked with ESP-IDF **v5.4.2** (builds with no warnings). The CMake files also handle
v5.0–v5.2, where the drivers are in the `driver` component.

```sh
. $HOME/esp/esp-idf/export.sh
cd ay-emul
idf.py set-target esp32          # classic ESP32 only: S2/S3/C3 have no DAC + I2S DMA as used here
idf.py menuconfig                # optional: "AY-3-8910 emulator" menu
idf.py build flash monitor
```

On boot the console (UART0, 115200) shows the DAC setup, the latency range and,
after about 4 s, the measured output rate. Every 10 s it then prints the counters
and the render CPU load of core 1.

### Main Kconfig options (`AY-3-8910 emulator` menu)

| Option | Default | |
|--------|---------|---|
| `AY_SAMPLE_RATE` | 44100 | per-channel output rate (22050..48000) |
| `AY_BLOCK_FRAMES` | 128 | frames per render block / `dac_continuous_write` |
| `AY_DMA_DESC_NUM` | 4 | DMA descriptors (each holds half a block) |
| `AY_DAC_CLK_APLL` | y | APLL clock: exact integer I2S divider, no jitter |
| `AY_DAC_MONO` | n | `DAC_CHANNEL_MODE_SIMUL`, same mono mix on both pins |
| `AY_DAC_FREQ_IS_PER_CHANNEL` | y | ALTER-mode `freq_hz` semantics (see below) |
| `AY_QUANTIZE_*` | noise shaping | or TPDF dither, or plain rounding |
| `AY_OUTPUT_GAIN_PERCENT` | 100 | 100 = worst-case 3-channel peak just fits |
| `AY_DEFAULT_CLOCK_HZ` | 1773400 | ZX Spectrum 128; changeable at runtime with CONFIG |
| `AY_PACKAGE_8910/8912` | 8910 | 8912 ignores R15 |
| `AY_UART_BAUD` | 921600 | |
| `AY_RING_EVENTS` | 1024 | event queue between the cores (8 bytes per event) |
| `AY_TIMELINE_LEAD_SAMPLES` | 2048 | lead of the first timestamped write (46 ms) |
| `AY_IO_MIRROR` | n | mirror R14/R15 to GPIOs (lists of pins per bit) |

### Sample rate and the DAC driver

The firmware uses the ESP-IDF v5 `driver/dac_continuous.h` API (not the legacy
`driver/dac.h` or `i2s_set_dac_mode`). Internally that driver uses the I2S0 peripheral
and its DMA, so nothing else in the firmware touches I2S.

- `freq_hz` sets the I2S WS (frame) rate. In the driver,
  `esp_driver_dac/esp32/dac_dma.c` computes `bclk = freq_hz * 2`, `mclk = bclk * 16`.
  In `DAC_CHANNEL_MODE_ALTER` each WS period puts one 16-bit slot on each channel, so
  **per-channel rate = `freq_hz`**, and the DMA consumes 2 × `freq_hz` samples per
  second. The docs don't state this outright; it matches the driver code and
  other users (arduino-audio-tools' ESP32 V2 driver uses `freq_hz = sample_rate`
  for interleaved stereo). If your IDF version behaves differently, the measured rate
  shows it (PING and log), and `AY_DAC_FREQ_IS_PER_CHANNEL=n` switches to
  `freq_hz = 2 × rate`.
- 44.1 kHz stereo is reachable, so there's no need to fall back to 32 kHz. APLL is the default clock:
  the driver sets APLL to an integer multiple of the 1.4112 MHz master clock, so the
  I2S divider is exact. With PLL_D2 (160 MHz) the divider is 113.38 (fractional): the
  average rate is still within about 1 ppm, but with some cycle jitter.
- The rate is **measured** at runtime (frames written per second of `esp_timer`, once
  the DMA queue is full). It is reported in the PING status (`measured_rate_centihz`)
  and in the log. Expect 44100 Hz ± the crystal tolerance (±10–20 ppm).
- On ESP32 the DMA slots are 16 bits wide and only the high byte reaches the DAC.
  `CONFIG_DAC_DMA_AUTO_16BIT_ALIGN=y` (default) lets the driver widen the 8-bit
  samples. With it off, the firmware widens them itself.

### Latency

`dac_continuous_write()` in IDF v5 splits any write smaller than two DMA buffers into
two halves. With the DMA buffer sized to one block, every 128-frame block becomes two
64-frame descriptors, so the DMA queue holds `DESC_NUM × BLOCK/2` = 256 frames.

| | frames | ms @ 44.1 kHz |
|---|---|---|
| wait for the next block start (untimed writes) | 0–128 | 0–2.9 |
| DMA queue ahead of the new block | 256 | 5.8 |
| **total, event received → sound at the pin** | 256–384 | **5.8–8.7** |
| UART: one 6-byte WRITE_REGS at 921600 / a 19-byte FRAME at 115200 | | 0.07 / 1.65 |

Timestamped writes (WRITE_REGS_AT) are sample-exact on the device but add the
configurable lead (2048 samples = 46 ms) on purpose, to absorb host jitter.

## Protocol reference

Frame: `0xAA | CMD | LEN | PAYLOAD[LEN] | CRC8`. LEN ≤ 64. CRC-8 with polynomial 0x07,
init 0x00, no reflection, no final XOR (CRC-8/SMBUS; `crc("123456789") = 0xF4`), over
CMD, LEN and PAYLOAD. All multi-byte fields are **little-endian**. Replies use
`CMD | 0x80`.

| CMD | Name | Payload | Semantics |
|-----|------|---------|-----------|
| 0x01 | WRITE_REGS | n × (reg, value), n = 0..32 | Applied in order at the start of the next render block. |
| 0x02 | WRITE_REGS_AT | u16 delay, n × (reg, value), n = 0..31 | Delta timeline: due `delay` samples after the previous timestamped write. All pairs of one command share the time. n = 0 only advances the timeline. The first one after boot/RESET is placed `lead` samples after the block it arrives in. A late one is applied at once and counted; more than 4410 samples late re-anchors the timeline to now + lead. |
| 0x03 | FRAME | R0..R13 (14 bytes) + flags | R0–R12 always written. R13 only if flags bit0 = 1. |
| 0x04 | RESET | — | Fade out (5 ms), drop every event queued before it (including future timed ones), all registers 0 then R7 = 0xFF, timeline reset, fade in. |
| 0x05 | CONFIG | u32 clock_hz, u8 chip (0 AY, 1 YM), u8 stereo (0 ABC, 1 ACB, 2 mono), u8 master_volume | Volume is ramped (10 ms). A clock/chip/stereo change is applied under a 5 ms fade, keeping the register values. clock must be in 100 kHz … 64 × rate (2.82 MHz at 44.1 kHz), otherwise the command is rejected (err_cmd). |
| 0x06 | PING | — | Reply 0x86 STATUS (below). |

Rules:

- **Every R13 write restarts the envelope, even with an unchanged value.** Nothing in
  the chain deduplicates R13. In FRAME, use flags bit0 = 0 when the player did not
  write R13 (YM files mark this with R13 = 0xFF).
- Values are masked like the real chip: R1/R3/R5 & 0x0F, R6 & 0x1F, R8–R10 & 0x1F,
  R13 & 0x0F. Register numbers > 15 reject the whole command (err_cmd).
- R14/R15 are stored (and can be mirrored to GPIOs). In AY-3-8912 mode R15 is
  ignored. R7 bit 6/7 = port A/B direction (1 = output).
- Events are applied strictly in order. An untimed write queued behind a future
  timed write waits for it.
- Commands go through as a whole: if the ring has no room for all of a command's
  writes, the whole command is dropped (err_ring_full). A FRAME never lands half
  applied.
- Resync: a bad CRC or an impossible header (unknown CMD, or a LEN that CMD can't
  have) drops the frame and rescans the bytes after its 0xAA. A frame left half
  received for 50 ms of line idle is dropped the same way.

Examples:

```
PING                       AA 06 00 7E
RESET                      AA 04 00 54
WRITE_REGS R7=0x3E         AA 01 02 07 3E 11
CONFIG 1773400, AY, ABC, 255   AA 05 07 58 0F 1B 00 00 00 FF 71
WRITE_REGS_AT +882 R8=15   AA 02 04 72 03 08 0F FB
FRAME (A=0x0FC, vol 15)    AA 03 0F FC 00 00 00 00 00 00 3E 0F 00 00 00 00 00 00 16
```

STATUS reply (0x86, 56 bytes, little-endian):

| Off | Type | Field |
|-----|------|-------|
| 0 | u8 ×4 | protocol version (1), firmware major, minor, patch |
| 4 | u32 | sample rate (configured, per channel) |
| 8 | u32 | measured rate × 100 (0 until measured, ~3 s after boot) |
| 12 | u32 | err_crc: bad CRC |
| 16 | u32 | err_len: impossible LEN / bad header / truncated frame |
| 20 | u32 | err_cmd: invalid payload (reg > 15, bad CONFIG) |
| 24 | u32 | err_uart: UART FIFO/buffer overrun, framing errors |
| 28 | u32 | err_ring_full: commands dropped, ring full |
| 32 | u32 | err_late: timestamped writes applied late |
| 36 | u32 | err_dac: DMA underruns / DAC write timeouts |
| 40 | u32 | frames received with a good CRC |
| 44 | u16 | ring fill (events) |
| 46 | u16 | ring size |
| 48 | u32 | clock in use |
| 52 | u8 ×4 | chip, stereo, master volume, flags (bit0 DAC mono, bit1 AY-3-8912, bit2 noise shaping, bit3 TPDF) |

## Host side

### STM32 (`stm32/ay_link`)

Copy `stm32/ay_link/ay_link.[ch]` and `components/ay_proto/ay_proto.c` +
`include/ay_proto.h` into the project. Give it a write callback:

```c
#include "ay_link.h"
#include "ay_uart_dma.h"                     /* or your own blocking write */

ay_uart_dma_init(&huart2);
ay_link_init(ay_uart_dma_write, NULL);
ay_reset();
ay_config(1773400, AY_CHIP_AY, AY_STEREO_ABC, 255);
ay_write_reg(7, 0x3E);                       /* tone A on */
ay_write_regs((ay_reg_pair_t[]){{0, 0xFC}, {1, 0}, {8, 15}}, 3);
uint8_t regs[14] = {...};
ay_frame(regs, /*r13_written=*/0);           /* once per 50 Hz player tick */
ay_ping();                                   /* reply arrives via ay_link_rx_byte() */
```

`examples/stm32_hal/ay_uart_dma.c` double-buffers `HAL_UART_Transmit_DMA`: while one
buffer is sent, frames are appended to the other. It is safe to call from the main
loop and from ISRs (from an ISR it never waits; it drops a frame if both buffers are
full). It also receives status replies with `HAL_UART_Receive_IT`.
`examples/stm32_hal/ay_player_50hz.c` plays `demo_song.h` from flash from a 50 Hz
timer interrupt (TIM6 setup in the file header). To use another song, run
`python3 tools/ay_host.py export-c song.ym demo_song.h`.

### PC (`tools/ay_host.py`, Python 3 + pyserial)

```sh
pip install pyserial
python3 tools/ay_host.py -p /dev/ttyUSB0 ping
python3 tools/ay_host.py -p /dev/ttyUSB0 tone A 440 --seconds 3
python3 tools/ay_host.py -p /dev/ttyUSB0 demo
python3 tools/ay_host.py -p /dev/ttyUSB0 play song.ym [--loop] [--timed] [-v]
python3 tools/ay_host.py -p /dev/ttyUSB0 regs
python3 tools/ay_host.py info song.ym
python3 tools/ay_host.py export-c song.ym song.h
```

- YM2!/YM3!/YM3b/YM4!/YM5!/YM6!, raw or LHA-packed. YM files are usually packed
  with LHA `-lh5-`; that is decoded in pure Python (checked byte for byte against the
  `lhafile` package). For other LHA methods, unpack with `lha x` or `7z x` first.
- R13 = 0xFF in the file means "not written": sent as FRAME flags bit0 = 0.
- YM5/YM6 special effects (SID voice, digidrums, sync-buzzer) are not emulated.
  Their bits in R1/R3/R5/R6/R8–R10 are masked off.
- Frame mode paces FRAME commands with `time.perf_counter` (sleep to 1.5 ms before
  the deadline, then spin). `--timed` sends WRITE_REGS_AT with
  `delay = sample_rate / frame_rate` (fractional part carried). The device then
  places every frame sample-exactly, whatever the USB/OS jitter, at the cost of the
  46 ms lead. Over very long plays the PC and ESP32 crystals drift apart (tens of
  ppm). If err_late starts counting, the device re-anchors on its own.
- `.ym` files default to `--chip ym` (they are Atari ST dumps, 2 MHz), and the demo
  to `ay`.

## Test sequence (bench bring-up)

1. **Power and pops.** Flash, connect only the analog stage and a scope or amp. On
   reset you should see a slow 0 → 1.65 V ramp at GPIO25/26 (before the coupling cap)
   and no click at the amp.
2. **Log.** `idf.py monitor`: `DAC stereo ALTER, freq_hz=44100 ... latency 5.8 .. 8.7 ms`,
   then after ~4 s `measured output rate 44100.xx Hz`. An error there means the ALTER
   rate semantics differ (see above).
3. **Link.** `ay_host.py -p PORT ping`: firmware version, measured rate, all
   error counters at 0.
4. **Pitch.** `ay_host.py -p PORT tone A 440`: 439.83 Hz (period 252 at 1.7734 MHz)
   on the left output. A tuner or scope should agree within the crystal tolerance.
   `tone C 440` comes out on the right, `tone B 440` on both.
5. **Envelope and R13.** `ay_host.py -p PORT regs`, then `8 0x10`, `7 0x3e`, `0 0xfc`,
   `11 0x00`, `12 0x10`, `13 9`. That is a single decay. Typing `13 9` again must
   retrigger it every time.
6. **Music.** `ay_host.py -p PORT demo`, then `play some.ym`, then `play some.ym --timed -v`
   (watch `late` and `ring_full` stay 0).
7. **Robustness.** Unplug and replug the UART wire while playing: err_crc/err_len
   count, playback recovers. `ping` afterwards.
8. **STM32.** Flash the HAL example: the demo tune should loop. Read `g_ay_status`
   in the debugger (updated once per loop).
9. **Load.** The console line `core1 render x.x%` gives the CPU share of the render
   loop. Expect roughly 25–40 % at 44.1 kHz stereo.

## PC tests (no hardware)

```sh
make -C components/ay_proto/test run     # protocol: CRC, resync, bad CRC, LEN 64/65, split frames
make -C test_host check                  # engine, synth, quantiser, float vs double, Python <-> C
make -C test_host wav                    # test_host/test_song.wav: what the DAC would output
```

`test_host/engine_test` feeds protocol bytes through the real parser, command
handler, ring and engine. It checks: when each write is applied (to the
sample), delta timelines, late events and re-anchoring, RESET flushing future events,
ring-full handling, CONFIG validation and fades, PING contents, the volume ramp, and
R13 never being deduplicated.
`test_host/py_compat_test.py [song.ym ...]` runs `ay_host.py` with a captured
serial port and pipes the bytes into `device_sim` (the firmware code on the PC),
in both frame and timed mode.

## Design decisions and assumptions

1. **Engine split.** Everything between the UART bytes and the 8-bit codes
   (`ay_proto`, `ay_cmd`, `ay_engine`, `ay_synth`, `quantize.h`) is portable C with
   no IDF headers, so it is unit-tested on a PC. `uart_task.c` and `audio_task.c` only
   hold the driver glue.
2. **Inter-core link.** One SPSC ring (free-running 32-bit indices, release/acquire
   C11 atomics, all lock-free on Xtensa) carries register writes. Two side channels
   are not in the ring. RESET is a single atomic word, generation | head-at-reset:
   it must overtake future timed events, and a 32-bit word can't tear. CONFIG is a
   one-writer seqlock, so a RESET right after it can't discard it. The consumer reads
   the head *before* the RESET word. If it ever sees events pushed after a RESET, it
   also sees that RESET (release on the head store), so it never applies post-reset
   events before the reset.
3. **No locks in the audio path.** The audio task has no malloc, no printf/log
   and no mutex of its own after start-up. `dac_continuous_write()` takes the
   driver's internal mutex (uncontended) and blocks on its descriptor queue. That
   is what paces the loop.
4. **Untimed writes at block start.** The head is read once per block. Commands that
   arrive mid-block wait for the next block, at most 2.9 ms.
5. **R13 semantics.** Never deduplicated anywhere. FRAME carries an explicit
   "R13 written" flag, because "same value as last time" ≠ "not written".
6. **Reset state.** All registers 0, then R7 = 0xFF (all tone/noise off; ports as
   outputs driving 0 if mirrored), as the spec asks. A real AY resets R7 to 0.
7. **ayumi in float.** `-fsingle-precision-constant` + a typedef. Checked on the PC
   against the double build: 99 dB SNR over the first 40 ms, and < 0.01 dB level
   difference per 100 ms over a whole song. (Sample-exact comparison over longer
   stretches is meaningless: float places an internal chip tick a few ns differently,
   and after a register write the noise LFSR phase shifts. Both results are equally
   valid.) The DC filter's float running sum is recomputed exactly every 1024 samples.
   Only `ayumi_configure`/`set_pan` use double (configuration time). The disassembly
   of the render path has no soft-float calls.
8. **8-bit output.** DC removed, then scaled so that the worst case (all three
   channels stepping to full level at once, measured peak 1.505) just fits in ±127.
   Real tunes peak around ±110 codes at about −14 dBFS RMS. First-order error-feedback
   noise shaping (error clamped to ±1 LSB after saturation) is 5 dB better below
   3.5 kHz than rounding on quiet fades, and digital silence stays exactly at 128.
   TPDF dither is available but hisses on silence.
9. **Linear panning,** A/C at 10 %/90 % (slight crossfeed, like resistor-mixed AY
   stereo). Mono = 0.5/0.5/0.5.
10. **Fades instead of hard changes.** RESET and clock/chip/stereo changes are applied
    at the bottom of a 5 ms fade. Master volume uses a one-pole smoother (10 ms).
    Power-up and shutdown ramp the DC level (raised cosine, 300 ms). Shutdown is hooked
    into `esp_restart()` via `esp_register_shutdown_handler`. A power cut obviously
    can't be ramped.
11. **Watchdog.** The audio task subscribes to the task watchdog and feeds it every
    16 blocks. The idle task on core 1 still runs (the render load is well below
    100 %), so `ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1` stays useful.
12. **Stacks.** Both tasks get 4 KB. Large state (`struct ayumi` ≈ 12 KB, the ring
    8 KB, the parser) is static, not on a stack. The biggest stack user is the
    command handler's 256-byte event batch.
13. **UART.** Driver ISR on core 0 (installed from the UART task). RX FIFO threshold
    32 bytes, RX timeout 2 symbols, for low latency. On a FIFO/buffer overflow
    the input is flushed and the parser reset (err_uart).
14. **Assumptions.** Classic ESP32 at 240 MHz, rev ≥ 1 (rev 0 has a broken APLL:
    turn `AY_DAC_CLK_APLL` off). Nothing else uses I2S0, APLL, GPIO16/17/25/26. Wi-Fi/BT
    are not used. Default chip clock 1773400 Hz. YM files default to the YM chip type.

## Troubleshooting

- **Pitch an octave off / measured rate half or double:** flip
  `AY_DAC_FREQ_IS_PER_CHANNEL`.
- **Left and right swapped:** `AY_DAC_SWAP_LR`, or swap the wires.
- **err_dac counting:** DMA underruns. Raise `AY_DMA_DESC_NUM` (costs latency), and
  check that nothing else runs at high priority on core 1.
- **err_late counting in `--timed` mode:** the host sends too late. Raise
  `AY_TIMELINE_LEAD_SAMPLES`, or lower the USB-UART latency timer
  (FTDI: `setserial /dev/ttyUSB0 low_latency`).
- **err_ring_full:** the host sends faster than real time (e.g. timed writes far
  ahead). Raise `AY_RING_EVENTS` or pace the host.
- **No reply to PING:** TX/RX swapped, missing GND, or wrong baud.

## Licenses

ayumi is © Peter Sovietov, MIT license (`components/ayumi/LICENSE`). Local changes
are listed in `components/ayumi/README.vendor.md`.
