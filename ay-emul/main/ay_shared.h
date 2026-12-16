/*
 * State shared between the UART task (core 0, producer) and the audio task
 * (core 1, consumer). Only C11 atomics are used. No mutexes, no critical
 * sections.
 *
 *  - ay_ring_t: single-producer/single-consumer event ring. Free-running 32-bit
 *    head/tail indices. The producer writes the slots, then publishes head
 *    with a release store. The consumer reads head with acquire, reads the slots,
 *    then publishes tail with release, so the slot can be reused.
 *  - reset_word: (generation << 16) | (ring head & 0xFFFF) at the time of
 *    the RESET. One atomic word, so the consumer always gets a matching pair.
 *  - CONFIG: seqlock (odd seq = write in progress). One writer, one reader.
 *  - Counters: relaxed atomic increments (atomic RMW via S32C1I on Xtensa).
 *    Most have one writer. err_cmd (UART task + audio task, rare) and err_dac
 *    (audio task + DAC ISR) have two, which is safe because fetch_add is atomic.
 */
#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"

#define AY_FW_VERSION_MAJOR 1
#define AY_FW_VERSION_MINOR 0
#define AY_FW_VERSION_PATCH 0

/* 32-bit atomics must be lock-free (Xtensa: plain loads/stores + memw, S32C1I for RMW). */
_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "32-bit atomics must be lock-free");

/* ------------------------------------------------------------- events */

#define AY_EV_REG       0u      /* write reg <- val */
#define AY_EV_NOP       1u      /* only advances the timeline (WRITE_REGS_AT with no pairs) */

#define AY_EVF_TIMED    0x01u   /* delta is valid: timeline += delta, then apply at timeline */

typedef struct {
    uint8_t  type;
    uint8_t  reg;
    uint8_t  val;
    uint8_t  flags;
    uint32_t delta;             /* samples after the previous timed event */
} ay_event_t;

_Static_assert(sizeof(ay_event_t) == 8, "ay_event_t should stay 8 bytes");

#define AY_RING_SIZE    ((unsigned)CONFIG_AY_RING_EVENTS)
#define AY_RING_MASK    (AY_RING_SIZE - 1u)
_Static_assert((AY_RING_SIZE & AY_RING_MASK) == 0, "CONFIG_AY_RING_EVENTS must be a power of two");
_Static_assert(AY_RING_SIZE <= 32768u, "reset_word keeps 16 bits of the head index");

typedef struct {
    atomic_uint head;           /* written by producer only */
    atomic_uint tail;           /* written by consumer only */
    ay_event_t  ev[AY_RING_SIZE];
} ay_ring_t;

/* ------------------------------------------------------------- shared block */

typedef struct {
    ay_ring_t ring;

    /* RESET: producer -> consumer */
    atomic_uint reset_word;

    /* CONFIG mailbox (seqlock): producer -> consumer */
    atomic_uint cfg_seq;
    atomic_uint cfg_clock;
    atomic_uint cfg_packed;     /* chip | stereo << 8 | volume << 16 */

    /* Applied configuration, consumer -> producer (for the status reply) */
    atomic_uint active_clock;
    atomic_uint active_packed;

    /* Error counters */
    atomic_uint err_crc;        /* UART task */
    atomic_uint err_len;        /* UART task */
    atomic_uint err_cmd;        /* UART task (+ audio task if a reconfigure fails) */
    atomic_uint err_uart;       /* UART task */
    atomic_uint err_ring_full;  /* UART task */
    atomic_uint frames_ok;      /* UART task */
    atomic_uint err_late;       /* audio task */
    atomic_uint err_dac;        /* audio task + DAC ISR (both on core 1, RMW is atomic) */

    atomic_uint measured_rate_centihz;  /* audio task */
    atomic_uint render_load_permille;   /* audio task: render CPU time / real time, last ~1 s */

    atomic_uint shutdown_req;   /* any task -> audio task */
    atomic_uint shutdown_done;  /* audio task -> requester */
} ay_shared_t;

extern ay_shared_t g_ay;

static inline uint32_t ay_pack_cfg(uint8_t chip, uint8_t stereo, uint8_t volume)
{
    return (uint32_t)chip | ((uint32_t)stereo << 8) | ((uint32_t)volume << 16);
}

static inline void ay_count(atomic_uint *c)
{
    atomic_fetch_add_explicit(c, 1u, memory_order_relaxed);
}

/* ---------------------------------------------------- producer side (UART task) */

/* Push n events as one unit: all or nothing, made visible together. */
static inline bool ay_ring_push(const ay_event_t *e, unsigned n)
{
    ay_ring_t *r = &g_ay.ring;
    unsigned h = atomic_load_explicit(&r->head, memory_order_relaxed);   /* own index */
    unsigned t = atomic_load_explicit(&r->tail, memory_order_acquire);   /* slots before t are free */
    if (AY_RING_SIZE - (h - t) < n) {
        return false;
    }
    for (unsigned i = 0; i < n; i++) {
        r->ev[(h + i) & AY_RING_MASK] = e[i];
    }
    atomic_store_explicit(&r->head, h + n, memory_order_release);
    return true;
}

static inline unsigned ay_ring_fill(void)
{
    unsigned h = atomic_load_explicit(&g_ay.ring.head, memory_order_acquire);
    unsigned t = atomic_load_explicit(&g_ay.ring.tail, memory_order_acquire);
    return h - t;
}

/* RESET: everything queued so far is to be discarded by the consumer. */
static inline void ay_post_reset(void)
{
    unsigned h = atomic_load_explicit(&g_ay.ring.head, memory_order_relaxed);
    unsigned w = atomic_load_explicit(&g_ay.reset_word, memory_order_relaxed);
    unsigned gen = ((w >> 16) + 1u) & 0xFFFFu;
    atomic_store_explicit(&g_ay.reset_word, (gen << 16) | (h & 0xFFFFu), memory_order_release);
}

static inline void ay_post_config(uint32_t clock_hz, uint8_t chip, uint8_t stereo, uint8_t volume)
{
    unsigned s = atomic_load_explicit(&g_ay.cfg_seq, memory_order_relaxed);
    atomic_store_explicit(&g_ay.cfg_seq, s + 1u, memory_order_relaxed);         /* odd: writing */
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&g_ay.cfg_clock, clock_hz, memory_order_relaxed);
    atomic_store_explicit(&g_ay.cfg_packed, ay_pack_cfg(chip, stereo, volume), memory_order_relaxed);
    atomic_store_explicit(&g_ay.cfg_seq, s + 2u, memory_order_release);         /* even: done */
}

/* Initialise g_ay with the Kconfig defaults (call before starting tasks). */
void ay_shared_init(uint32_t clock_hz, uint8_t chip, uint8_t stereo, uint8_t volume);
