/*
 * ay_link: host-side (STM32 or any MCU) sender for the ESP32 AY emulator.
 *
 * Portable C99, no HAL dependency. Add to your project:
 *   stm32/ay_link/ay_link.c, ay_link.h
 *   components/ay_proto/ay_proto.c, components/ay_proto/include/ay_proto.h
 *
 * You provide one callback, write(), that sends bytes on the UART. It must
 * either send them before it returns, or copy them (the frame buffer is
 * reused by the next call). See examples/stm32_hal/ay_uart_dma.c for a
 * double-buffered DMA version.
 *
 * The senders keep no shared state (each frame is built on the stack), so
 * they may be called from several contexts (main loop and a timer ISR) if
 * write() itself is safe for that, like examples/stm32_hal/ay_uart_dma.c.
 * Frames from different contexts can interleave in any order.
 * ay_link_rx_byte() keeps parser state: call it from one context only
 * (e.g. the UART RX ISR).
 */
#ifndef AY_LINK_H
#define AY_LINK_H

#include <stddef.h>
#include <stdint.h>

#include "ay_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return 0 on success, non-zero on failure (the ay_* call then returns AY_LINK_ERR_IO). */
typedef int (*ay_link_write_fn)(void *user, const uint8_t *data, size_t len);
/* Called from ay_link_rx_byte() when a status reply arrives. */
typedef void (*ay_link_status_fn)(void *user, const ay_status_t *status);

#define AY_LINK_OK          0
#define AY_LINK_ERR_ARG     (-1)
#define AY_LINK_ERR_IO      (-2)
#define AY_LINK_ERR_INIT    (-3)

typedef struct {
    uint8_t reg;
    uint8_t val;
} ay_reg_pair_t;

void ay_link_init(ay_link_write_fn write, void *user);
void ay_link_set_status_cb(ay_link_status_fn cb, void *user);

/* RESET: all registers 0, R7 = 0xFF, the timestamp timeline restarts. */
int ay_reset(void);

/*
 * CONFIG. clock_hz: e.g. 1773400 (ZX 128), 2000000 (Atari ST); must be below
 * 64 * output rate (2.82 MHz at 44.1 kHz). chip: AY_CHIP_AY / AY_CHIP_YM.
 * stereo: AY_STEREO_ABC / AY_STEREO_ACB / AY_STEREO_MONO. volume: 0..255.
 */
int ay_config(uint32_t clock_hz, uint8_t chip, uint8_t stereo, uint8_t master_volume);

/* One register write, applied as soon as possible. */
int ay_write_reg(uint8_t reg, uint8_t val);

/*
 * Several writes, applied in order as soon as possible. More than 32 pairs
 * are split into several frames. The device applies each frame within one
 * render block (frames are never torn), but two frames may land in
 * neighbouring blocks.
 */
int ay_write_regs(const ay_reg_pair_t *pairs, size_t n);

/*
 * Timestamped writes. delay_samples (output samples, 44100/s by default) is
 * counted from the previous timestamped write (delta timeline). The first
 * one after RESET is placed about CONFIG_AY_TIMELINE_LEAD_SAMPLES ahead of
 * the device's current position. n may be 0 (only advances the timeline).
 * More than 31 pairs are split; the extra frames get delay 0.
 */
int ay_write_regs_at(uint16_t delay_samples, const ay_reg_pair_t *pairs, size_t n);

/*
 * One player frame: R0..R13. r13_written != 0 also writes R13 (which
 * restarts the envelope, even with the same value). Pass 0 when the player
 * did not touch R13 in this frame.
 */
int ay_frame(const uint8_t regs14[14], int r13_written);

/* Ask for a status reply; it arrives through ay_link_rx_byte() -> status callback. */
int ay_ping(void);

/* Feed every byte received from the ESP32 (reply parser). */
void ay_link_rx_byte(uint8_t byte);
/* Call when the RX line has been idle for a while (optional; drops a half reply). */
void ay_link_rx_idle(void);

/* Last status received (valid if ay_link_status_count() > 0). Not ISR-safe to read while rx runs. */
const ay_status_t *ay_link_last_status(void);
uint32_t ay_link_status_count(void);

#ifdef __cplusplus
}
#endif

#endif /* AY_LINK_H */
