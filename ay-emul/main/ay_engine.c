/*
 * ay_engine.c: see ay_engine.h.
 *
 * Scheduling rules:
 *  - At the start of each block, the ring head is read once (acquire). Only
 *    events published before that are looked at during the block. So an
 *    untimed write is applied at the start of the block after it arrives.
 *  - The RESET word is read after the head snapshot (see ay_shared.h for
 *    why that order matters).
 *  - Events are applied strictly in order. An untimed event is due at once.
 *    A timed event is due at timeline += delta. The first timed event after
 *    boot/RESET anchors the timeline at block_start + lead_samples.
 *  - A timed event that is already past due is applied at once and counted
 *    (err_late). If it is later than resync_samples, the timeline is
 *    re-anchored to now + lead_samples.
 *  - RESET: fade out (events on hold), drop every event queued before the
 *    RESET, reset the chip and the timeline, fade back in.
 *  - CONFIG: the volume is smoothed with no fade. A clock/chip/stereo change
 *    fades out, reconfigures, and fades back in.
 */
#include "ay_engine.h"

#include <math.h>
#include <string.h>

#include "ay_shared.h"
#include "quantize.h"

#if CONFIG_AY_QUANTIZE_NOISE_SHAPING
#define QUANT(q, v)     ay_quant_shape((q), (v))
#elif CONFIG_AY_QUANTIZE_TPDF
#define QUANT(q, v)     ay_quant_tpdf((q), (v))
#else
#define QUANT(q, v)     ((void)(q), ay_quant_round(v))
#endif

#define PEND_RESET      0x01u
#define PEND_RECONFIG   0x02u
#define PEND_MUTE       0x04u

static ay_engine_cfg_t E;
static ay_synth_t s_synth;                          /* ~12 KB, static */
static ay_quant_t s_ql, s_qr;
static uint64_t s_pos;                              /* sample index of the next block's first sample */

/* event scheduling */
static unsigned   s_tail;
static unsigned   s_head_snap;
static bool       s_have_front;
static ay_event_t s_front;
static uint64_t   s_front_due;
static bool       s_anchored;
static uint64_t   s_timeline;
static uint64_t   s_next_due;
static bool       s_events_paused;

/* control */
static unsigned s_reset_gen_seen;
static unsigned s_cfg_seen;
static unsigned s_pending;
static uint32_t s_pend_clock;
static uint8_t  s_pend_chip, s_pend_stereo;
static uint8_t  s_volume;

/* gain */
static float s_fade, s_fade_step;
static float s_gain, s_gain_target, s_gain_coef;

static ay_engine_apply_hook_t s_hook;

/* ------------------------------------------------------------ control */

static void publish_active(void)
{
    atomic_store_explicit(&g_ay.active_clock, s_synth.clock_hz, memory_order_relaxed);
    atomic_store_explicit(&g_ay.active_packed, ay_pack_cfg(s_synth.chip, s_synth.stereo, s_volume),
                          memory_order_relaxed);
}

static void quant_reset(void)
{
    ay_quant_init(&s_ql, 0x1234567u);
    ay_quant_init(&s_qr, 0x7654321u);
}

static void check_reset(void)
{
    unsigned w = atomic_load_explicit(&g_ay.reset_word, memory_order_acquire);
    if ((w >> 16) != s_reset_gen_seen && !(s_pending & PEND_RESET)) {
        s_pending |= PEND_RESET;
        s_events_paused = true;                     /* hold everything until the reset is done */
    }
}

static void check_config(void)
{
    unsigned s1 = atomic_load_explicit(&g_ay.cfg_seq, memory_order_acquire);
    if (s1 == s_cfg_seen || (s1 & 1u)) {
        return;                                     /* nothing new, or a write in progress */
    }
    uint32_t clock = atomic_load_explicit(&g_ay.cfg_clock, memory_order_relaxed);
    uint32_t packed = atomic_load_explicit(&g_ay.cfg_packed, memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&g_ay.cfg_seq, memory_order_relaxed) != s1) {
        return;                                     /* torn read: retry next block */
    }
    s_cfg_seen = s1;
    uint8_t chip = (uint8_t)(packed & 0xFFu);
    uint8_t stereo = (uint8_t)((packed >> 8) & 0xFFu);
    s_volume = (uint8_t)((packed >> 16) & 0xFFu);
    s_gain_target = (float)s_volume * (1.0f / 255.0f);
    if (clock != s_synth.clock_hz || chip != s_synth.chip || stereo != s_synth.stereo) {
        s_pend_clock = clock;
        s_pend_chip = chip;
        s_pend_stereo = stereo;
        s_pending |= PEND_RECONFIG;
    }
    publish_active();
}

static void do_reset(void)
{
    unsigned w = atomic_load_explicit(&g_ay.reset_word, memory_order_acquire);
    s_reset_gen_seen = w >> 16;
    /* Skip everything queued before the RESET. The 16-bit head is rebuilt
     * relative to our tail, and only ever moved forward. */
    unsigned dist = ((w & 0xFFFFu) - (s_tail & 0xFFFFu)) & 0xFFFFu;
    if (dist <= AY_RING_SIZE) {
        s_tail += dist;
    }
    if (s_head_snap - s_tail > AY_RING_SIZE) {      /* tail moved past our snapshot */
        s_head_snap = s_tail;
    }
    atomic_store_explicit(&g_ay.ring.tail, s_tail, memory_order_release);
    s_have_front = false;
    s_anchored = false;                             /* timeline reset */
    ay_synth_reset(&s_synth);
    quant_reset();
    s_events_paused = false;
}

/* Called when a fade-out reaches zero. */
static void do_pending(uint64_t now)
{
    if (s_pending & PEND_RECONFIG) {
        if (!ay_synth_reconfigure(&s_synth, s_pend_clock, s_pend_chip, s_pend_stereo)) {
            ay_count(&g_ay.err_cmd);                /* the UART task validates; should not happen */
        }
        publish_active();
        s_pending &= ~PEND_RECONFIG;
    }
    if (s_pending & PEND_RESET) {
        do_reset();
        s_pending &= ~PEND_RESET;
        s_next_due = (s_tail != s_head_snap) ? now : UINT64_MAX;
    }
    /* PEND_MUTE stays set: the fade holds at zero. */
}

static void service_events(uint64_t now, uint64_t block_start)
{
    for (;;) {
        if (!s_have_front) {
            if (s_tail == s_head_snap) {
                s_next_due = UINT64_MAX;
                return;
            }
            s_front = g_ay.ring.ev[s_tail & AY_RING_MASK];
            s_have_front = true;
            if (s_front.flags & AY_EVF_TIMED) {
                if (!s_anchored) {
                    s_timeline = block_start + E.lead_samples;
                    s_anchored = true;
                }
                s_timeline += s_front.delta;
                s_front_due = s_timeline;
            } else {
                s_front_due = 0;
            }
        }
        if (s_front_due > now) {
            s_next_due = s_front_due;
            return;
        }
        if ((s_front.flags & AY_EVF_TIMED) && s_front_due < now) {
            ay_count(&g_ay.err_late);               /* applied now, as soon as possible */
            if (now - s_front_due > E.resync_samples) {
                s_timeline = now + E.lead_samples;  /* re-anchor: the next delta counts from here */
            }
        }
        if (s_front.type == AY_EV_REG) {
            ay_synth_write(&s_synth, s_front.reg, s_front.val);
            if (s_hook) {
                s_hook(now, s_front.reg, s_front.val);
            }
        }
        s_tail++;
        s_have_front = false;
    }
}

/* ------------------------------------------------------------ API */

bool ay_engine_init(const ay_engine_cfg_t *cfg, ay_synth_io_cb_t io_cb, void *io_ctx)
{
    E = *cfg;
    if (!ay_synth_init(&s_synth, E.sample_rate, E.clock_hz, E.chip, E.stereo, E.pan_side, E.has_port_b)) {
        return false;
    }
    ay_synth_set_io_cb(&s_synth, io_cb, io_ctx);
    if (io_cb) {
        io_cb(io_ctx, s_synth.regs[7], s_synth.regs[14], s_synth.regs[15]);
    }
    s_pos = 0;
    s_have_front = false;
    s_anchored = false;
    s_events_paused = false;
    s_pending = 0;
    s_next_due = UINT64_MAX;
    s_volume = E.volume;
    s_gain_target = (float)s_volume * (1.0f / 255.0f);
    s_gain = s_gain_target;
    /* one-pole smoother: ~95 % of a step within volume_ramp_ms */
    s_gain_coef = 1.0f - expf(-3.0f / ((float)E.volume_ramp_ms * 0.001f * (float)E.sample_rate));
    s_fade = 0.0f;                                  /* fade in from silence */
    s_fade_step = 1.0f / ((float)E.fade_ms * 0.001f * (float)E.sample_rate);
    quant_reset();
    s_tail = atomic_load_explicit(&g_ay.ring.tail, memory_order_relaxed);
    s_reset_gen_seen = atomic_load_explicit(&g_ay.reset_word, memory_order_acquire) >> 16;
    s_cfg_seen = atomic_load_explicit(&g_ay.cfg_seq, memory_order_acquire) & ~1u;
    s_hook = NULL;
    publish_active();
    return true;
}

void ay_engine_render(uint8_t *out, int frames)
{
    /* head first, then reset (ordering argument in ay_shared.h) */
    s_head_snap = atomic_load_explicit(&g_ay.ring.head, memory_order_acquire);
    check_reset();
    check_config();
    if (s_events_paused) {
        s_next_due = UINT64_MAX;
    } else if (s_have_front) {
        s_next_due = s_front_due;
    } else {
        s_next_due = (s_tail != s_head_snap) ? 0 : UINT64_MAX;
    }

    const uint64_t block_start = s_pos;
    const float scale = E.out_scale;
    for (int i = 0; i < frames; i++) {
        const uint64_t now = block_start + (uint64_t)i;
        if (now >= s_next_due) {
            service_events(now, block_start);
        }

        if (s_pending) {
            s_fade -= s_fade_step;
            if (s_fade <= 0.0f) {
                s_fade = 0.0f;
                do_pending(now);
            }
        } else if (s_fade < 1.0f) {
            s_fade += s_fade_step;
            if (s_fade > 1.0f) {
                s_fade = 1.0f;
            }
        }

        float l, r;
        ay_synth_render(&s_synth, &l, &r);
        s_gain += (s_gain_target - s_gain) * s_gain_coef;
        const float g = s_gain * s_fade * scale;
        if (E.mono_out) {
            out[i] = QUANT(&s_ql, 128.0f + 0.5f * (l + r) * g);
        } else {
            if (E.swap_lr) {
                float t = l;
                l = r;
                r = t;
            }
            out[2 * i] = QUANT(&s_ql, 128.0f + l * g);
            out[2 * i + 1] = QUANT(&s_qr, 128.0f + r * g);
        }
    }
    s_pos += (uint64_t)frames;
    /* free the consumed slots once per block */
    atomic_store_explicit(&g_ay.ring.tail, s_tail, memory_order_release);
}

void ay_engine_request_mute(void)
{
    s_pending |= PEND_MUTE;
}

bool ay_engine_muted(void)
{
    return (s_pending & PEND_MUTE) && s_fade == 0.0f;
}

uint64_t ay_engine_position(void)
{
    return s_pos;
}

const ay_synth_t *ay_engine_synth(void)
{
    return &s_synth;
}

void ay_engine_set_apply_hook(ay_engine_apply_hook_t hook)
{
    s_hook = hook;
}
