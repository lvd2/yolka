/*
 * ay_synth: AY-3-8910 / YM2149 register file on top of ayumi.
 * Portable C (no ESP-IDF headers), so it can also be built and tested on a PC
 * (see test_host/).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ayumi.h"

#define AY_SYNTH_CHIP_AY        0u
#define AY_SYNTH_CHIP_YM        1u
#define AY_SYNTH_STEREO_ABC     0u
#define AY_SYNTH_STEREO_ACB     1u
#define AY_SYNTH_STEREO_MONO    2u

/* Called when R7, R14 or R15 changes (I/O port mirroring). */
typedef void (*ay_synth_io_cb_t)(void *ctx, uint8_t r7, uint8_t r14, uint8_t r15);

typedef struct {
    struct ayumi ay;            /* ~12 KB with float; keep the synth static, not on a stack */
    uint8_t  regs[16];
    uint32_t sample_rate;
    uint32_t clock_hz;
    uint8_t  chip;
    uint8_t  stereo;
    bool     has_port_b;        /* false = AY-3-8912: writes to R15 are ignored */
    float    pan_side;          /* 0 .. 0.5 */
    ay_synth_io_cb_t io_cb;
    void    *io_ctx;
} ay_synth_t;

/* Valid register widths, as on the real chip. */
extern const uint8_t ay_synth_reg_mask[16];

/* ayumi needs clock / (8 * 8 * sample_rate) < 1. */
bool ay_synth_clock_ok(uint32_t sample_rate, uint32_t clock_hz);

/* Returns false (and leaves s unusable) if the clock is out of range. */
bool ay_synth_init(ay_synth_t *s, uint32_t sample_rate, uint32_t clock_hz,
                   uint8_t chip, uint8_t stereo, float pan_side, bool has_port_b);

void ay_synth_set_io_cb(ay_synth_t *s, ay_synth_io_cb_t cb, void *ctx);

/* Chip reset: all registers 0, then R7 = 0xFF (tone and noise off on all channels). */
void ay_synth_reset(ay_synth_t *s);

/*
 * Register write. The value is masked to the register width. Every R13 write
 * restarts the envelope, even with the same value (no deduplication anywhere).
 */
void ay_synth_write(ay_synth_t *s, uint8_t reg, uint8_t val);

/*
 * Change clock / chip type / stereo mode. The registers are kept and written
 * again into a freshly configured ayumi (this restarts the envelope). Call
 * it while the output is faded out. Returns false if the clock is out of
 * range; nothing is changed then.
 */
bool ay_synth_reconfigure(ay_synth_t *s, uint32_t clock_hz, uint8_t chip, uint8_t stereo);

/* One output sample pair, DC removed, roughly in [-1.5, 1.5]. */
static inline void ay_synth_render(ay_synth_t *s, float *left, float *right)
{
    ayumi_process(&s->ay);
    ayumi_remove_dc(&s->ay);
    *left = (float)s->ay.left;
    *right = (float)s->ay.right;
}
