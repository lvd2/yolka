/*
 * ay_engine: the consumer side of the audio path. It applies events from the
 * ring at their sample positions, renders the AY, handles fades and master
 * volume, and converts to 8-bit DAC codes.
 *
 * Portable: depends only on ay_shared.h (C11 atomics), ay_synth and
 * quantize.h, so the same code is unit-tested on a PC (test_host/).
 * Single instance (static state). It is called only from the audio task.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ay_synth.h"

typedef struct {
    uint32_t sample_rate;
    uint32_t clock_hz;
    uint8_t  chip;              /* AY_SYNTH_CHIP_* */
    uint8_t  stereo;            /* AY_SYNTH_STEREO_* */
    uint8_t  volume;            /* master volume 0..255 */
    bool     has_port_b;
    bool     mono_out;          /* one output channel ((L+R)/2) instead of interleaved L,R */
    bool     swap_lr;
    float    pan_side;          /* 0..0.5 */
    float    out_scale;         /* DAC codes per unit of ayumi output */
    uint32_t fade_ms;
    uint32_t volume_ramp_ms;
    uint32_t lead_samples;      /* timeline anchor offset for the first timed event */
    uint32_t resync_samples;    /* re-anchor when a timed event is later than this */
} ay_engine_cfg_t;

/* Returns false if the clock is out of range for the sample rate. */
bool ay_engine_init(const ay_engine_cfg_t *cfg, ay_synth_io_cb_t io_cb, void *io_ctx);

/*
 * Render 'frames' frames into out[] (frames * channels bytes, 0..255).
 * Takes the ring head snapshot, looks for RESET and CONFIG, then renders.
 * Untimed writes queued before this call take effect at its first sample.
 * The output fades in from silence after init.
 */
void ay_engine_render(uint8_t *out, int frames);

/* Fade out and hold silence (used before shutdown). */
void ay_engine_request_mute(void);
/* true once a requested mute has fully faded out */
bool ay_engine_muted(void);

/* Sample index of the next block's first sample. */
uint64_t ay_engine_position(void);

/* Read-only access, for tests and diagnostics. */
const ay_synth_t *ay_engine_synth(void);

/* Test hook: called for every applied register write (NULL to disable). */
typedef void (*ay_engine_apply_hook_t)(uint64_t sample, uint8_t reg, uint8_t val);
void ay_engine_set_apply_hook(ay_engine_apply_hook_t hook);
